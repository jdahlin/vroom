#!/usr/bin/env python3
"""cxx-libcxx-tests.py: libc++'s own test suite (libcxx/test/std) through vpp.

Each *.pass.cpp test is compiled by `vpp -x c++ -c` against the installed
libc++ headers (LIBCXX_INC, default clang 23's) and libcxx/test/support,
linked by clang++ -stdlib=libc++ and run; a *.compile.pass.cpp test is only
compiled.  Only tests that clang++ itself builds and passes with the same
flags count (the reference, cached): the rest are SKIP.

The standard is the newest of c++23, c++20, c++17 the test does not mark
UNSUPPORTED.  Tests with REQUIRES or XFAIL lines, or
ADDITIONAL_COMPILE_FLAGS, are skipped for now (lit features we do not model).

Per test: PASS, REFUSED (vpp's first error), CRASH (vpp died or timed out),
LINK, FAIL (the program failed where clang's passed).  Results are cached in
build/cxx-libcxx-tests.json keyed by the test's and vpp's size and mtime.
bench/cxx-libcxx-tests.passing lists the passing tests: losing one is an
error; --bless rewrites it.

    bench/cxx-libcxx-tests.py [-j N] [--fast] [--bin-dir DIR] [-v] [--bless] [--limit N] [PATTERN]

Iterate with --fast (a few areas); run the whole suite every few rounds.
"""
import argparse, json, os, re, subprocess, sys, tempfile, threading
from collections import Counter
from concurrent.futures import ThreadPoolExecutor

R = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))


def work_dir():
    """VROOM_WORK, else work/ of this checkout or of the main one (a worktree has none)"""
    if 'VROOM_WORK' in os.environ:
        return os.environ['VROOM_WORK']
    if os.path.isdir(f'{R}/work/testsuites'):
        return f'{R}/work'
    common = subprocess.run(['git', '-C', R, 'rev-parse', '--git-common-dir'],
                            capture_output=True, text=True).stdout.strip()
    return os.path.join(os.path.dirname(os.path.abspath(os.path.join(R, common))), 'work')


TS = work_dir() + '/testsuites/llvm/libcxx/test'
# --fast: one directory per area, a few hundred tests, under a minute
FAST = ('containers/sequences/vector/', 'utilities/optional/', 'utilities/tuple/',
        'strings/basic.string/string.cons/', 'algorithms/alg.sorting/',
        'utilities/memory/unique.ptr/', 'concepts/', 'iterators/predef.iterators/')
LIBCXX = os.environ.get('LIBCXX_INC', '/usr/lib/llvm-23/include/c++/v1')
CLANGXX = os.environ.get('CLANGXX', 'clang++-23')
CACHE = f'{R}/build/cxx-libcxx-tests.json'
PASSING = f'{R}/bench/cxx-libcxx-tests.passing'
STDS = ('c++23', 'c++20', 'c++17')
FLAGS = ['-nostdinc++', '-isystem', LIBCXX, '-I', f'{TS}/support',
         '-D_LIBCPP_HARDENING_MODE=_LIBCPP_HARDENING_MODE_NONE',
         '-Wno-everything']


def choose_std(text):
    """The -std for a test, or None when it is skipped (with why)."""
    if re.search(r'^//\s*(REQUIRES|XFAIL|ADDITIONAL_COMPILE_FLAGS)', text, re.M):
        return None, 'lit features'
    unsup = ' '.join(re.findall(r'^//\s*UNSUPPORTED:(.*)', text, re.M))
    for s in STDS:
        if not re.search(r'(^|[\s,])' + re.escape(s) + r'($|[\s,])', unsup):
            return s, ''
    return None, 'standard'


def sh(cmd, timeout):
    try:
        p = subprocess.run(cmd, capture_output=True, text=True, timeout=timeout,
                           errors='replace')
        return p.returncode, p.stderr + p.stdout
    except subprocess.TimeoutExpired:
        return -999, 'timeout'


def build_and_run(cc, src, std, tmp, compile_only, timeout):
    """(status, detail) for one compiler: cc is 'clang' or a vpp path."""
    base = os.path.join(tmp, os.path.relpath(src, TS).replace('/', '__'))
    obj, exe = base + '.o', base + '.exe'
    flags = ['-x', 'c++', f'-std={std}'] + FLAGS + ['-O1']
    if cc == 'clang':
        cmd = [CLANGXX, '-stdlib=libc++'] + flags + ['-c', src, '-o', obj]
    else:
        cmd = ['nice', '-n', '15', cc] + flags + ['-c', src, '-o', obj]
    rc, out = sh(cmd, timeout)
    if rc == -999:
        return 'CRASH', 'timeout'
    if rc != 0:
        if cc != 'clang' and (rc < 0 or rc > 1):
            return 'CRASH', f'exit {rc}'
        m = re.search(r'error: (.*)', out)
        return 'REFUSED', (m.group(1) if m else out.strip()[:200])[:200]
    if compile_only:
        return 'PASS', ''
    rc, out = sh([CLANGXX, '-stdlib=libc++', '-fuse-ld=lld', obj, '-o', exe,
                  '-lc++abi', '-pthread', '-latomic'], 60)
    if rc != 0:
        m = re.search(r'(undefined symbol: .*|error: .*)', out)
        return 'LINK', (m.group(1) if m else out.strip()[:200])[:200]
    rc, out = sh([exe], timeout)
    for f in (obj, exe):
        try:
            os.unlink(f)
        except OSError:
            pass
    if rc != 0:
        return 'FAIL', f'exit {rc}: ' + out.strip()[-160:]
    return 'PASS', ''


def stamp(path):
    s = os.stat(path)
    return f'{s.st_size}:{int(s.st_mtime)}'


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('-j', type=int, default=8)
    ap.add_argument('--bin-dir', default=os.environ.get('VCC_BIN', f'{R}/build/linux/src'))
    ap.add_argument('-v', action='store_true')
    ap.add_argument('--bless', action='store_true')
    ap.add_argument('--limit', type=int, default=0)
    ap.add_argument('--fast', action='store_true', help='only the FAST directories')
    ap.add_argument('--timeout', type=int, default=60)
    ap.add_argument('pattern', nargs='?', default='')
    a = ap.parse_args()
    vpp = os.path.join(a.bin_dir, 'vpp')
    if not os.path.isdir(TS):
        sys.exit(f'{TS} missing: bench/fetch-testsuites.sh llvm')
    tests = []
    for d, _, fs in os.walk(f'{TS}/std'):
        for f in fs:
            if f.endswith('.pass.cpp'):
                p = os.path.join(d, f)
                rel = os.path.relpath(p, TS)
                if a.fast and not any(rel.startswith('std/' + d) for d in FAST):
                    continue
                if a.pattern in rel:
                    tests.append(p)
    tests.sort()
    if a.limit:
        tests = tests[:a.limit]
    try:
        cache = json.load(open(CACHE))
    except (OSError, ValueError):
        cache = {}
    vkey = stamp(vpp)
    lock = threading.Lock()

    def save():
        with lock:
            text = json.dumps(cache)
        open(CACHE, 'w').write(text)
    tmp = tempfile.mkdtemp(prefix='libcxx-tests-')

    def one(src):
        name = os.path.relpath(src, TS)
        std, why = choose_std(open(src, errors='replace').read())
        if std is None:
            return name, ('SKIP', why)
        e = cache.get(name, {})
        tk = stamp(src)
        co = src.endswith('.compile.pass.cpp')
        if e.get('src') != tk or 'ref' not in e:
            e = {'src': tk, 'ref': build_and_run('clang', src, std, tmp, co, a.timeout)}
        if e['ref'][0] != 'PASS':
            with lock:
                cache[name] = e
            return name, ('SKIP', 'clang: ' + e['ref'][0])
        if e.get('vpp') != vkey or 'res' not in e:
            e['vpp'] = vkey
            e['res'] = build_and_run(vpp, src, std, tmp, co, a.timeout)
        with lock:
            cache[name] = e
        return name, tuple(e['res'])

    results = {}
    with ThreadPoolExecutor(a.j) as ex:
        for i, (name, r) in enumerate(ex.map(one, tests)):
            results[name] = r
            if a.v and r[0] != 'SKIP':
                print(f'{r[0]:8} {name}  {r[1]}', flush=True)
            if (i + 1) % 500 == 0:
                save()
                print(f'... {i + 1}/{len(tests)}', file=sys.stderr, flush=True)
    os.makedirs(os.path.dirname(CACHE), exist_ok=True)
    save()

    counts = Counter(r[0] for r in results.values())
    print('  '.join(f'{k} {v}' for k, v in sorted(counts.items())))
    groups = Counter()
    for r in results.values():
        if r[0] in ('REFUSED', 'CRASH', 'LINK', 'FAIL'):
            groups[(r[0], re.sub(r'\bL\d+', 'L…', re.sub(r"'[^']*'", "'…'", r[1]))[:120])] += 1
    for (k, msg), n in groups.most_common(40):
        print(f'{n:6}  {k:7} {msg}')

    passing = sorted(n for n, r in results.items() if r[0] == 'PASS')
    try:
        known = set(open(PASSING).read().split())
    except OSError:
        known = set()
    lost = sorted(n for n in known if n in results and results[n][0] != 'PASS')
    if a.bless and not a.pattern and not a.limit and not a.fast:
        open(PASSING, 'w').write(''.join(p + '\n' for p in passing))
        print(f'blessed {len(passing)} passing tests')
        return 0
    for n in lost:
        print(f'LOST {n}: {results[n][0]} {results[n][1]}')
    return 1 if lost else 0


if __name__ == '__main__':
    sys.exit(main())

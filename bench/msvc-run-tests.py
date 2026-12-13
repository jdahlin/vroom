#!/usr/bin/env python3
"""Run programs of src/test/cxx/run (or another suite) natively on Windows: vpp builds each for
x86_64-pc-windows-msvc, MSVC's link.exe links it in the VM (bench/msvc-run-tests.ps1), it runs, its exit code is clang++ -O2's on Linux."""
import re, argparse, glob, hashlib, os, subprocess, sys, tarfile, tempfile, time
from concurrent.futures import ThreadPoolExecutor

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import msvc_common

R = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SCP = ['-P', '2222', '-o', 'UserKnownHostsFile=' + os.path.expanduser('~/vm/winmsvc/run/known_hosts'), '-o', 'LogLevel=ERROR']


def judge(lines, kind, sources=None, all_sources=None, ran=None, built=(), cached=(), pattern='', n=0, skipped=0):
    """Compare result lines with bench/msvc-run-known.txt.  KIND is the oracle kind of the run whose rows apply
    besides the gaps: 'oracle' (clang for MinGW under Wine, the VM) or 'cioracle' (clang for MSVC on Windows, CI)."""
    sources = sources or {}
    all_sources = all_sources or {}
    ran = ran or {l.split()[1] for l in lines}
    known = {}
    for l in open(f'{R}/bench/msvc-run-known.txt'):
        if l.strip() and not l.startswith('#'):
            name, k, result, why = l.rstrip('\n').split('\t')
            if k in ('gap', kind):
                known[name] = (k, result)
    unexpected = 0
    known_count = {'oracle': 0, 'cioracle': 0, 'gap': 0}
    for l in lines:
        words = l.split()
        name = words[1]
        stage = 'FAIL'
        if not known.get(name, ('', 'x'))[1]:
            stage = 'COMPILE'
        if name in known and words[0] == stage and ' '.join(words[2:]) == known[name][1]:
            known_count[known[name][0]] += 1
            continue
        if name in known and l.startswith('PASS'):
            print(f'XPASS {name} passes but is listed in bench/msvc-run-known.txt')
            unexpected += 1
        elif name in known:
            print(f'{l}  (listed with: {known[name][1]})')
            unexpected += 1
        elif not l.startswith('PASS'):
            print(l)
            unexpected += 1
    for name, (k, _) in known.items():
        if name in all_sources and name not in ran and not pattern and n >= 5000:
            known_count[k] += 1
    counts = {k: sum(l.startswith(k) for l in lines) for k in ('PASS', 'FAIL', 'LINK')}
    print(f'msvc-run-tests: {counts["PASS"]} pass, {unexpected} unexpected, {known_count["oracle"] + known_count["cioracle"]} oracle differences, {known_count["gap"]} known gaps (of {len(lines)}; {len(cached)} from the cache; {skipped} the oracle does not build)')
    return 1 if unexpected else 0


def main():
    a = argparse.ArgumentParser(description=__doc__)
    a.add_argument('-n', type=int, default=100)
    a.add_argument('-O', default='1')
    a.add_argument("-j", type=int, default=10)
    a.add_argument('--suite', default='cxx/run')
    a.add_argument('--ext', default='cpp')
    a.add_argument('--on-windows', action='store_true', help='compile on Windows too: vpp-self.exe in the VM (default: vpp on Linux)')
    a.add_argument('--no-cache', action='store_true', help='run every test again (results are cached per test text, compiler and runtime library)')
    a.add_argument('--emit', metavar='TGZ', help='CI: write the selected sources (sources.txt) to TGZ and stop; Windows compiles them and takes clang++ for MSVC as the oracle')
    a.add_argument('--judge', metavar='FILE', help='CI (on Windows): judge the result lines of bench/msvc-run-tests.ps1 in FILE against the known rows; --emit selected the tests')
    a.add_argument('pattern', nargs='?', default='')
    o = a.parse_args()
    tests = sorted(glob.glob(f'{R}/src/test/{o.suite}/*{o.pattern}*.{o.ext}'))
    tests = [t for t in tests if not any(k in open(t, errors='replace').read() for k in ('__FILE__', 'assert', 'cxx-run-units', 'source_location', 'arm_neon.h', 'arm_acle.h', 'arm_sve.h'))]
    tests = tests[::max(1, len(tests) // o.n)]
    inc = msvc_common.system_includes(R)
    flags = ['--target=x86_64-pc-windows-msvc', '-std=gnu++23', '-w', f'-O{o.O}', '-x', 'c++' if o.ext == 'cpp' else 'c', '-c']
    for i in inc:
        flags += ['-isystem', i]
    if o.judge:
        lines = [l.strip() for l in open(o.judge, errors='replace') if l.startswith(('PASS', 'FAIL', 'LINK', 'COMPILE', 'CRASH', 'EMPTY'))]
        skipped = sum(l.startswith('SKIP') for l in open(o.judge, errors='replace'))
        return judge(lines, 'cioracle', skipped=skipped)
    tmp = tempfile.mkdtemp(dir=os.environ.get('TMPDIR'))


    def test_flags(t):
        m = re.search(r'cxx-run-flags:([^*\n]*)', open(t, errors='replace').read())
        return m.group(1).split() if m else []

    def one(t):
        n = os.path.basename(t).rsplit('.', 1)[0]
        r = subprocess.run([f'{R}/build/linux/src/vpp'] + flags + test_flags(t) + [t, '-o', f'{tmp}/{n}.obj'], capture_output=True)
        return n if r.returncode == 0 else None

    sources = {os.path.basename(t).rsplit('.', 1)[0]: t for t in tests}
    if o.emit:
        with open(f'{tmp}/sources.txt', 'w') as f:
            for n, t in sources.items():
                f.write(f'{n} {os.path.relpath(t, R)} {" ".join(test_flags(t))}\n')
        with tarfile.open(o.emit, 'w:gz') as tf:
            tf.add(f'{tmp}/sources.txt', arcname='sources.txt')
        print(f'{len(sources)} sources selected')
        return 0
    all_sources = dict(sources)
    mingw = os.environ.get('VCC_MINGW', '/source/vroom/work/llvm-mingw/llvm-mingw-20261104-ucrt-ubuntu-22.04-x86_64/bin')
    cache = f'{R}/build/msvc-run-expected'
    os.makedirs(cache, exist_ok=True)

    def expected(n):
        """the exit code of the program built by clang for x86_64-w64-mingw32 (the same data model, LLP64) under Wine"""
        key = f'{cache}/{n}.{hashlib.sha1(open(sources[n], "rb").read()).hexdigest()[:16]}'
        if os.path.exists(key):
            return n, int(open(key).read())
        exe = f'{tmp}/{n}.ref.exe'
        r = subprocess.run([f'{mingw}/x86_64-w64-mingw32-clang++', '-O2', '-w', '-std=gnu++23'] + test_flags(sources[n]) + ['-static', sources[n], '-o', exe], capture_output=True)
        if r.returncode:
            return n, None
        code = subprocess.run(['wine', exe], capture_output=True, timeout=120).returncode
        open(key, 'w').write(str(code))
        return n, code

    started = time.time()
    vm = os.path.expanduser('~/vm/winmsvc')
    stamp = subprocess.run([f'{vm}/vm.sh', 'ssh', '"$((Get-Item C:\\vccself\\vpp-self.exe).LastWriteTimeUtc.Ticks)-$((Get-Item C:\\vccself\\msvc\\libvccrt.a).LastWriteTimeUtc.Ticks)"'], cwd=vm, capture_output=True, text=True).stdout.strip().splitlines()[-1]
    results = f'{R}/build/msvc-run-results/{hashlib.sha1((stamp + str(o.on_windows) + o.O).encode()).hexdigest()[:12]}'
    os.makedirs(results, exist_ok=True)

    def result_key(n):
        return f'{results}/{n}.{hashlib.sha1(open(all_sources[n], "rb").read()).hexdigest()[:16]}'
    sources = {n: t for n, t in sources.items() if not os.path.exists(result_key(n))} if not o.no_cache else sources
    cached = [n for n in {os.path.basename(t).rsplit('.', 1)[0] for t in tests} if os.path.exists(result_key(n))] if not o.no_cache else []
    with ThreadPoolExecutor(o.j) as ex:
        if o.on_windows:
            built = list(sources)
        else:
            built = [n for n in ex.map(one, tests) if n]
        want = dict(ex.map(expected, built))
    built = [n for n in built if want.get(n) is not None]
    open(f'{tmp}/expected.txt', 'w').write(''.join(f'{n} {want[n]}\n' for n in built))
    print(f'{len(built)} of {len(tests)} compile for the target ({time.time() - started:.1f} s: vpp and clang++, {o.j} jobs)')
    with tarfile.open(f'{tmp}/t.tgz', 'w:gz') as tf:
        for n in built:
            if o.on_windows:
                continue
            tf.add(f'{tmp}/{n}.obj', arcname=f'{n}.obj')
        if o.on_windows:
            open(f'{tmp}/sources.txt', 'w').write(''.join(f'{n} {os.path.relpath(sources[n], R)} {" ".join(test_flags(sources[n]))}\n' for n in built))
            tf.add(f'{tmp}/sources.txt', arcname='sources.txt')
        tf.add(f'{tmp}/expected.txt', arcname='expected.txt')
    subprocess.run(['scp', '-q', *SCP, f'{tmp}/t.tgz', 'Administrator@127.0.0.1:/runtests.tgz'], check=True, cwd=vm)
    p = subprocess.run([f'{vm}/vm.sh', 'ssh', '& Z:\\bench\\msvc-run-tests.ps1' + (' -Compile' if o.on_windows else '')], cwd=vm, capture_output=True, text=True, timeout=3000)
    print(f'VM total {time.time() - started:.1f} s since start; ' + ', '.join(l for l in p.stdout.splitlines() if l.startswith('TIME')))
    for l in p.stderr.splitlines():
        if l.startswith(('compile ', 'link ', 'retry ')):
            print(l)
    lines = [l for l in p.stdout.splitlines() if l.startswith(('PASS', 'FAIL', 'LINK', 'COMPILE'))]
    for l in lines:
        name = l.split()[1]
        if name in sources:
            open(result_key(name), 'w').write(l + '\n')
    for n in cached:
        lines.append(open(result_key(n)).read().strip())
    return judge(lines, 'oracle', sources=sources, all_sources=all_sources, ran={l.split()[1] for l in lines}, built=built, cached=cached, pattern=o.pattern, n=o.n)


sys.exit(main())

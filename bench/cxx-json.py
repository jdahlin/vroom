#!/usr/bin/env python3
"""
bench/cxx-json.py: how far vcc's C++ front end gets on nlohmann/json's unit
tests (doc/PLAN-cxx.md: "Progress is measured by bench/cxx-json.py").

Each test TU of work/cxx/json/src/tests (src/unit.cpp, the doctest main, and
src/unit-*.cpp; unit-comparison.cpp a second time as test-comparison_legacy)
is compiled by `vpp -x c++ -std=c++17 -c` against libc++, with the flags the
tests' CMakeLists.txt gives it (DOCTEST_CONFIG_SUPER_FAST_ASSERTS,
JSON_TEST_KEEP_MACROS, doctest and fifo_map on the include path;
JSON_NOEXCEPTION and -fno-exceptions for unit-disabled_exceptions.cpp,
JSON_USE_LEGACY_DISCARDED_VALUE_COMPARISON=1 for the legacy comparison),
one TU at a time under nice -n 15 with a timeout.  Per TU: ok, or its first
error: the refused subclause and the vcc source file:line of the refusal
(the error's "refused by vcc's" note), and whether the analysis got through
(the error is the code generator's).  The summary groups the TUs by first
error, most frequent first.

Results are cached in build/cxx-json.json, keyed by the TU's flags, its
file's size and mtime and vpp's: a rerun compiles again only what changed.

  bench/cxx-json.py [--bin-dir DIR] [--timeout S] [--force] [-v] [PATTERN]

--run [-j N]: also link and run each test program, as the tests' CMake does
(each test TU plus the doctest main unit.o; TEST_DATA_DIRECTORY =
work/cxx/json/json_test_data, working directory work/cxx/json):
  vcc      vpp's objects linked by vlink (clang++'s link line with vlink in
           place of ld.lld: libc++, libc++abi and glibc as shared libraries)
  vcc+lld  the same objects linked by ld.lld, tried when vcc's link or run
           fails, to tell vlink from vpp
  clang    clang++ -O0 objects linked by ld.lld, tried when vcc's does not
           pass: a test that fails there too is not vcc's
Per test: pass, fail (doctest's failing assertions), link (the linker's
first error), crash (signal), compile or timeout.  Cached in
build/cxx-json-run.json.
"""
import argparse
import json
import os
import re
import concurrent.futures
import shlex
import subprocess
import sys

B = os.path.dirname(os.path.abspath(__file__))
R = os.path.dirname(B)
JSON = os.path.join(R, 'work', 'cxx', 'json', 'src')
TESTS = os.path.join(JSON, 'tests')
LIBCXX = '/usr/lib/llvm-23/include/c++/v1'
CACHE = os.path.join(R, 'build', 'cxx-json.json')
GENERATED = os.path.join(R, 'build', 'cxx-json', 'include')


def tus():
    """(name, source, extra flags) for each test TU, as the tests' CMake
    builds them"""
    out = [('unit', os.path.join(TESTS, 'src', 'unit.cpp'), [])]
    for f in sorted(os.listdir(os.path.join(TESTS, 'src'))):
        if not (f.startswith('unit-') and f.endswith('.cpp')):
            continue
        extra = []
        if f == 'unit-disabled_exceptions.cpp':
            extra = ['-DJSON_NOEXCEPTION', '-fno-exceptions']
        out.append((f[:-4], os.path.join(TESTS, 'src', f), extra))
    out.append(('unit-comparison_legacy',
                os.path.join(TESTS, 'src', 'unit-comparison.cpp'),
                ['-DJSON_USE_LEGACY_DISCARDED_VALUE_COMPARISON=1']))
    return out


def common_flags():
    return ['-x', 'c++', '-std=c++17', '-nostdinc++', '-isystem', LIBCXX,
            '-I', os.path.join(JSON, 'include'),
            '-I', os.path.join(TESTS, 'thirdparty', 'doctest'),
            '-I', os.path.join(TESTS, 'thirdparty', 'fifo_map'),
            '-I', GENERATED,
            '-DDOCTEST_CONFIG_SUPER_FAST_ASSERTS', '-DJSON_TEST_KEEP_MACROS',
            '-DJSON_TEST_USING_MULTIPLE_HEADERS=0',
            '-Wno-deprecated', '-Wno-float-equal']


ERROR = re.compile(r'^(?P<where>[^:\s]+:\d+:\d+): error: (?P<message>.*)$')
REFUSED = re.compile(r"note: refused by vcc's (?P<site>\S+:\d+)")
RULES = re.compile(r'the rules of \[(?P<subclause>[^\]]+)\] are not implemented')


def first_error(stderr):
    """(message, subclause, vcc site, where) of the first error"""
    lines = stderr.splitlines()
    for i, line in enumerate(lines):
        m = ERROR.match(line)
        if not m:
            continue
        message = m.group('message')
        subclause = ''
        r = RULES.search(message)
        if r:
            subclause = r.group('subclause')
        site = ''
        for later in lines[i + 1:i + 6]:
            n = REFUSED.search(later)
            if n:
                site = n.group('site')
                break
            if ERROR.match(later):
                break
        return message, subclause, site, m.group('where')
    return '', '', '', ''


def key_of(vpp, source, flags):
    s = os.stat(source)
    v = os.stat(vpp)
    return json.dumps([source, s.st_size, int(s.st_mtime), v.st_size,
                       int(v.st_mtime), flags])


def run(vpp, name, source, flags, timeout):
    out = os.path.join(R, 'build', 'cxx-json', name + '.o')
    cmd = ['nice', '-n', '15', vpp] + flags + ['-c', source, '-o', out]
    try:
        p = subprocess.run(cmd, capture_output=True, text=True,
                           timeout=timeout)
    except subprocess.TimeoutExpired:
        return {'state': 'timeout'}
    if p.returncode == 0:
        return {'state': 'ok'}
    message, subclause, site, where = first_error(p.stderr)
    if not message:
        return {'state': 'crash', 'message': 'status %d' % p.returncode}
    state = 'analysis'
    if message.startswith('C++ code generation'):
        state = 'lowering'
    return {'state': state, 'message': message, 'subclause': subclause,
            'site': site, 'where': where}


def group_of(r):
    if r['state'] in ('ok', 'timeout', 'crash'):
        return r['state']
    if r.get('subclause'):
        return '[%s] %s' % (r['subclause'], r.get('site', ''))
    text = re.sub(r'\s+', ' ', r['message'])
    # a lowering refusal naming the entity: grouped by the construct the
    # mangler (or the analysis) did not handle, not by the entity
    m = re.search(r': the mangler does not handle (.*)$', text)
    if m:
        return 'symbol not mangled: ' + m.group(1)[:150]
    if text.startswith('C++ code generation does not handle a template member'):
        return 'C++ code generation: a template member whose definition was not instantiated'
    if r.get('site'):
        text += ' ' + r['site']
    return text[:110]


CLANGXX = 'clang++'
RUN_CACHE = os.path.join(R, 'build', 'cxx-json-run.json')
PLACEHOLDER = os.path.join(R, 'build', 'cxx-json-run', 'placeholder.o')
JSON_ROOT = os.path.join(R, 'work', 'cxx', 'json')
LLD = '/usr/lib/llvm-23/bin/ld.lld'


def link_template():
    """clang++'s link line for a program, with PLACEHOLDER.o for the
    objects and -o's argument, without the linker itself (-fuse-ld=lld)"""
    os.makedirs(os.path.dirname(PLACEHOLDER), exist_ok=True)
    open(PLACEHOLDER, 'a').close()
    p = subprocess.run([CLANGXX, '-stdlib=libc++', '-fuse-ld=lld', '-###',
                        PLACEHOLDER, '-o', 'PLACEHOLDER.exe'],
                       capture_output=True, text=True)
    lines = [l for l in p.stderr.splitlines() if l.startswith(' "')]
    return shlex.split(lines[-1])[1:]


def link_line(template, objs, exe):
    out = []
    i = 0
    while i < len(template):
        t = template[i]
        if t == PLACEHOLDER:
            out += objs
        elif t == '-o':
            out += ['-o', exe]
            i += 1
        else:
            out.append(t)
        i += 1
    return out


def clang_compile(source, flags, out, timeout):
    cmd = ['nice', '-n', '15', CLANGXX, '-O0', '-fPIE', '-c', source,
           '-o', out] + flags
    try:
        p = subprocess.run(cmd, capture_output=True, text=True,
                           timeout=timeout)
    except subprocess.TimeoutExpired:
        return 'timeout'
    if p.returncode == 0:
        return 'ok'
    return 'error'


DOCTEST_SUMMARY = re.compile(
    r'test cases:\s*(\d+) \|\s*(\d+) passed \|\s*(\d+) failed')


def run_program(exe, timeout):
    """{'state': pass|fail|crash|timeout, 'detail': ...}"""
    try:
        p = subprocess.run([exe], capture_output=True, text=True,
                           errors='replace', timeout=timeout, cwd=JSON_ROOT)
    except subprocess.TimeoutExpired:
        return {'state': 'timeout', 'detail': ''}
    text = p.stdout + p.stderr
    m = DOCTEST_SUMMARY.search(text)
    summary = ''
    if m:
        summary = '%s cases, %s failed' % (m.group(1), m.group(3))
    if p.returncode < 0:
        return {'state': 'crash',
                'detail': 'signal %d; %s' % (-p.returncode, summary)}
    if p.returncode == 0:
        return {'state': 'pass', 'detail': summary}
    # doctest's failing assertions: "file:line: ERROR: ..." and the lines
    # that explain it
    lines = text.splitlines()
    failures = []
    for i, l in enumerate(lines):
        if ': ERROR:' in l:
            failures.append(' / '.join(x.strip() for x in lines[i:i + 3]
                                       if x.strip()))
    detail = summary + '; ' + ' || '.join(failures[:3])
    if not failures:
        detail += ' ' + ' | '.join(lines[-3:])
    return {'state': 'fail', 'detail': detail[:700]}


def link_and_run(linker, template, objs, exe, timeout):
    cmd = [linker] + link_line(template, objs, exe)
    p = subprocess.run(cmd, capture_output=True, text=True, errors='replace')
    if p.returncode != 0:
        err = [l for l in (p.stderr + p.stdout).splitlines() if l.strip()]
        return {'state': 'link', 'detail': ' | '.join(err[:3])[:500]}
    return run_program(exe, timeout)


def run_mode(a, vpp):
    vlink = os.path.join(a.bin_dir, 'vlink')
    template = link_template()
    outdir = os.path.join(R, 'build', 'cxx-json-run')
    for sub in ('vcc', 'clang'):
        os.makedirs(os.path.join(outdir, sub), exist_ok=True)
    cache = {}
    if os.path.exists(RUN_CACHE) and not a.force:
        with open(RUN_CACHE) as f:
            cache = json.load(f)
    main_src = os.path.join(TESTS, 'src', 'unit.cpp')

    def vcc_object(name, source, extra):
        out = os.path.join(outdir, 'vcc', name + '.o')
        cmd = ['nice', '-n', '15', vpp] + common_flags() + extra + \
            ['-fPIE', '-c', source, '-o', out]
        try:
            p = subprocess.run(cmd, capture_output=True, text=True,
                               errors='replace', timeout=a.timeout * 4)
        except subprocess.TimeoutExpired:
            return None, 'timeout'
        if p.returncode != 0:
            message = first_error(p.stderr)[0]
            return None, 'compile: ' + (message or 'status %d' % p.returncode)
        return out, ''

    def clang_object(name, source, extra):
        out = os.path.join(outdir, 'clang', name + '.o')
        r = clang_compile(source, common_flags()[2:] + extra, out,
                          a.timeout * 8)
        if r != 'ok':
            return None
        return out

    def one(name, source, extra, main_vcc, main_clang):
        key = json.dumps([key_of(vpp, source, extra),
                          os.stat(vlink).st_mtime_ns])
        c = cache.get(name)
        if c and c.get('key') == key:
            return name, c
        res = {'key': key}
        obj, err = vcc_object(name, source, extra)
        if obj is None:
            res['vcc'] = {'state': 'compile', 'detail': err}
        else:
            exe = os.path.join(outdir, 'vcc', name + '.exe')
            res['vcc'] = link_and_run(vlink, template, [obj, main_vcc], exe,
                                      a.timeout)
            if res['vcc']['state'] != 'pass':
                exe = os.path.join(outdir, 'vcc', name + '-lld.exe')
                res['vcc+lld'] = link_and_run(LLD, template,
                                              [obj, main_vcc], exe,
                                              a.timeout)
        if res['vcc']['state'] != 'pass':
            cobj = clang_object(name, source, extra)
            if cobj is None or main_clang is None:
                res['clang'] = {'state': 'compile', 'detail': ''}
            else:
                exe = os.path.join(outdir, 'clang', name + '.exe')
                res['clang'] = link_and_run(LLD, template,
                                            [cobj, main_clang], exe,
                                            a.timeout)
        return name, res

    main_vcc, err = vcc_object('unit', main_src, [])
    if main_vcc is None:
        print('cxx-json --run: unit.cpp (the doctest main) does not '
              'compile: ' + err)
        return 1
    main_clang = clang_object('unit', main_src, [])
    results = {}
    names = []
    for n, s, e in tus():
        if n == 'unit':
            continue
        if a.pattern and a.pattern not in n:
            continue
        names.append((n, s, e))
    with concurrent.futures.ThreadPoolExecutor(max_workers=a.jobs) as ex:
        futs = [ex.submit(one, n, s, e, main_vcc, main_clang)
                for n, s, e in names]
        for f in concurrent.futures.as_completed(futs):
            n, r = f.result()
            results[n] = r
            cache[n] = r
            with open(RUN_CACHE, 'w') as fh:
                json.dump(cache, fh, indent=1, sort_keys=True)
            if a.v:
                print('%-40s %s' % (n, r['vcc']['state']), flush=True)
    counts = {}
    for n in sorted(results):
        r = results[n]
        v = r['vcc']['state']
        counts[v] = counts.get(v, 0) + 1
        if v == 'pass':
            continue
        line = '%-36s vcc %-7s' % (n, v)
        if 'vcc+lld' in r:
            line += ' vcc+lld %-7s' % r['vcc+lld']['state']
        if 'clang' in r:
            line += ' clang %-7s' % r['clang']['state']
        print(line)
        print('    ' + r['vcc'].get('detail', ''))
    print('cxx-json --run: %d tests: %s' % (len(results), ', '.join(
        '%d %s' % (c, k) for k, c in sorted(counts.items()))))
    return 0


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--bin-dir', default=os.environ.get('VCC_BIN') or
                    os.path.join(R, 'build', 'linux', 'src'))
    ap.add_argument('--timeout', type=int, default=60)
    ap.add_argument('--force', action='store_true')
    ap.add_argument('-v', action='store_true')
    ap.add_argument('--run', action='store_true')
    ap.add_argument('-j', '--jobs', type=int, default=4)
    ap.add_argument('pattern', nargs='?')
    a = ap.parse_args()
    vpp = os.path.join(a.bin_dir, 'vpp')
    if not os.path.isdir(TESTS):
        print('cxx-json: no %s (clone nlohmann/json into work/cxx/json/src)'
              % TESTS)
        return 0
    os.makedirs(GENERATED, exist_ok=True)
    data = os.path.join(GENERATED, 'test_data.hpp')
    want = ('#define TEST_DATA_DIRECTORY "%s"\n'
            % os.path.join(R, 'work', 'cxx', 'json', 'json_test_data'))
    old = None
    if os.path.exists(data):
        with open(data) as f:
            old = f.read()
    if old != want:
        # (rewritten when stale: a header from an older layout of the
        # test data made the data tests fail for both compilers)
        with open(data, 'w') as f:
            f.write(want)
    if a.run:
        return run_mode(a, vpp)
    cache = {}
    if os.path.exists(CACHE) and not a.force:
        with open(CACHE) as f:
            cache = json.load(f)
    results = {}
    for name, source, extra in tus():
        if a.pattern and a.pattern not in name:
            continue
        flags = common_flags() + extra
        key = key_of(vpp, source, flags)
        r = cache.get(name)
        if not r or r.get('key') != key:
            r = run(vpp, name, source, flags, a.timeout)
            r['key'] = key
            cache[name] = r
            with open(CACHE, 'w') as f:
                json.dump(cache, f, indent=1, sort_keys=True)
        results[name] = r
        if a.v:
            print('%-40s %s' % (name, group_of(r)))
    total = len(results)
    ok = sum(1 for r in results.values() if r['state'] == 'ok')
    analysed = sum(1 for r in results.values()
                   if r['state'] in ('ok', 'lowering'))
    print('cxx-json: %d TUs: %d through the analysis, %d through -c'
          % (total, analysed, ok))
    groups = {}
    for name, r in results.items():
        if r['state'] == 'ok':
            continue
        groups.setdefault(group_of(r), []).append(name)
    for g, names in sorted(groups.items(), key=lambda x: (-len(x[1]), x[0])):
        print('%4d  %s' % (len(names), g))
        if a.v:
            print('      ' + ' '.join(sorted(names)))
    return 0


if __name__ == '__main__':
    sys.exit(main())

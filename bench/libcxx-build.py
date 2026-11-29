#!/usr/bin/env python3
"""libcxx-build.py: compile libc++ and libc++abi themselves with vpp and link them.

The reference is a clang build of the runtimes (the setup, once):

    bench/fetch-testsuites.sh llvm-runtimes
    cmake -G Ninja -S work/testsuites/llvm-runtimes/runtimes -B build/libcxx-ref \\
      -DLLVM_ENABLE_RUNTIMES='libcxx;libcxxabi' -DCMAKE_C_COMPILER=clang-23 \\
      -DCMAKE_CXX_COMPILER=clang++-23 -DCMAKE_BUILD_TYPE=Release \\
      -DCMAKE_EXPORT_COMPILE_COMMANDS=ON -DLIBCXX_INCLUDE_TESTS=OFF \\
      -DLIBCXXABI_INCLUDE_TESTS=OFF -DLIBCXX_INCLUDE_BENCHMARKS=OFF \\
      -DLIBCXXABI_USE_LLVM_UNWINDER=OFF
    ninja -C build/libcxx-ref -j 8 cxx cxxabi

This script reads build/libcxx-ref/compile_commands.json, runs each command of
the shared libraries' translation units (cxx_shared, cxxabi_shared_objects; the
static targets compile the same sources) with vpp in place of clang++, objects
into build/libcxx-vpp/ (same relative paths as the reference's), then runs
CMake's link commands for libc++abi.so.1.0 and libc++.so.1.0 (ninja -t
commands) on those objects, with clang++ as the linker driver.

Flags dropped from the reference's command lines (none that changes code):
  -fdiagnostics-color           colour codes in vpp's messages
  -Xclang -fno-pch-timestamp    clang's PCH only
  -MD -MT x -MF x               dependency file (not needed here)
  -fdebug-prefix-map=...        debug info paths, no -g

Per TU: OK, REFUSED (vpp's first error), CRASH (died, signal or timeout).
Results are cached in build/libcxx-build.json keyed by the source's and vpp's
size and mtime (and the command line).  Exit 0 only when every TU compiled and
both libraries linked.

    bench/libcxx-build.py [-j N] [--pattern RE] [--bin-dir DIR] [--no-link] [--no-cache] [-v]
"""
import argparse, json, os, re, shlex, subprocess, sys, threading
from collections import defaultdict
from concurrent.futures import ThreadPoolExecutor

R = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
REF = os.path.realpath(f'{R}/build/libcxx-ref')
OUT = f'{R}/build/libcxx-vpp'
CACHE = f'{R}/build/libcxx-build.json'
TIMEOUT = 120
SHARED = ('/cxx_shared.dir/', '/cxxabi_shared_objects.dir/')


def adapt(command, vpp, out):
    """the reference's command line for vpp, or None parts dropped"""
    a = shlex.split(command)
    r = [vpp]
    i = 1
    while i < len(a):
        x = a[i]
        if x in ('-MD', '-fdiagnostics-color'):
            pass
        elif x in ('-MT', '-MF'):
            i += 1
        elif x == '-Xclang' and a[i + 1] == '-fno-pch-timestamp':
            i += 1
        elif x.startswith('-fdebug-prefix-map='):
            pass
        elif x == '-o':
            i += 1
            r += ['-o', out]
        else:
            r.append(x)
        i += 1
    return r


def first_error(text):
    for line in text.splitlines():
        if re.search(r'\berror:|\bfatal error:', line):
            return line
    return text.strip().splitlines()[-1] if text.strip() else '(no output)'


def short(msg, ref_dirs=(R,)):
    """the message without the location, and with names generalised enough to group"""
    m = re.sub(r'^\S+?:\d+:\d+: (fatal )?error: ', '', msg)
    return m.replace(R + '/', '')


def stamp(path):
    try:
        s = os.stat(path)
        return f'{s.st_size}:{int(s.st_mtime)}'
    except OSError:
        return '?'


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('-j', type=int, default=8)
    ap.add_argument('--pattern', default='')
    ap.add_argument('--bin-dir', default=f'{R}/build/linux/src')
    ap.add_argument('--no-link', action='store_true')
    ap.add_argument('--no-cache', action='store_true')
    ap.add_argument('-v', action='store_true')
    o = ap.parse_args()
    vpp = os.path.abspath(f'{o.bin_dir}/vpp')
    if not os.path.exists(f'{REF}/compile_commands.json'):
        sys.exit('no build/libcxx-ref: see the top of this file for the setup')
    db = json.load(open(f'{REF}/compile_commands.json'))
    tus = [e for e in db if any(s in e['output'] for s in SHARED)]
    allcount = len(tus)
    if o.pattern:
        tus = [e for e in tus if re.search(o.pattern, e['file'])]
    vstamp = stamp(vpp)
    try:
        cache = {} if o.no_cache else json.load(open(CACHE))
    except (OSError, ValueError):
        cache = {}
    lock = threading.Lock()

    def rel(e):
        return os.path.relpath(e['output'], REF)

    def run(e):
        out = f'{OUT}/{rel(e)}'
        os.makedirs(os.path.dirname(out), exist_ok=True)
        cmd = adapt(e['command'], vpp, out)
        key = '|'.join([stamp(e['file']), vstamp, ' '.join(cmd[1:])])
        c = cache.get(rel(e))
        if c and c['key'] == key and (c['status'] != 'OK' or os.path.exists(out)):
            return rel(e), c['status'], c['msg']
        try:
            r = subprocess.run(['nice', '-n', '15'] + cmd, capture_output=True, text=True,
                               cwd=e['directory'], timeout=TIMEOUT)
            if r.returncode == 0:
                st, msg = 'OK', ''
            elif r.returncode < 0:
                st, msg = 'CRASH', f'signal {-r.returncode}: ' + first_error(r.stderr)
            else:
                msg = first_error(r.stderr)
                st = 'REFUSED' if re.search(r'error:', r.stderr) else 'CRASH'
        except subprocess.TimeoutExpired:
            st, msg = 'CRASH', f'timeout {TIMEOUT} s'
        with lock:
            cache[rel(e)] = {'key': key, 'status': st, 'msg': msg}
        return rel(e), st, msg

    with ThreadPoolExecutor(o.j) as ex:
        res = list(ex.map(run, tus))
    os.makedirs(os.path.dirname(CACHE), exist_ok=True)
    if not o.pattern or True:
        old = {}
        try:
            old = json.load(open(CACHE))
        except (OSError, ValueError):
            pass
        old.update(cache)
        json.dump(old, open(CACHE, 'w'), indent=0)

    count = defaultdict(int)
    groups = defaultdict(list)
    for name, st, msg in res:
        count[st] += 1
        if o.v:
            print(f'{st:8} {name}' + (f'  {short(msg)}' if msg else ''))
        if st != 'OK':
            groups[(st, short(msg))].append(name)
    print(f'{len(res)} TUs ({allcount} in the shared libraries): ' +
          ', '.join(f'{k} {count[k]}' for k in ('OK', 'REFUSED', 'CRASH')))
    for (st, msg), names in sorted(groups.items(), key=lambda kv: -len(kv[1])):
        print(f'{len(names):4}  {st}: {msg[:200]}\n        e.g. {names[0]}')

    ok = count['OK'] == len(res) and len(res) == allcount
    if o.no_link or o.pattern:
        return 0 if count['OK'] == len(res) else 1
    if count['OK'] != len(res):
        print('link: skipped (not every TU compiled)')
        return 1
    return 0 if link() and compare_exports() else 1


def exported(path):
    p = subprocess.run(['nm', '-D', '--defined-only', path], capture_output=True, text=True)
    return {l.split()[-1] for l in p.stdout.splitlines() if len(l.split()) >= 3}


def compare_exports():
    """The dynamic symbol tables against clang's libraries: everything clang
    exports must be exported (vpp's visibility rules are clang's); extra
    exports are only counted."""
    ok = True
    for lib in ('libc++.so.1.0', 'libc++abi.so.1.0'):
        ref = exported(f'{REF}/lib/{lib}')
        got = exported(f'{OUT}/lib/{lib}')
        missing, extra = sorted(ref - got), sorted(got - ref)
        print(f'exports {lib}: clang {len(ref)}, vpp {len(got)}, missing {len(missing)}, extra {len(extra)}')
        for n in missing[:5]:
            print('   missing', n)
        for n in extra[:3]:
            print('   extra', n)
        ok = ok and not missing
    return ok


def link():
    cmds = subprocess.run(['ninja', '-C', REF, '-t', 'commands', 'cxxabi_shared', 'cxx_shared'],
                          capture_output=True, text=True).stdout.splitlines()
    cmds = [c for c in cmds if ' -shared ' in c]
    cmds.sort(key=lambda c: 'libc++abi.so' not in c.split(' -o ')[1].split()[0])  # abi first
    os.makedirs(f'{OUT}/lib', exist_ok=True)
    good = True
    for c in cmds:
        c = c.strip()
        c = re.sub(r'^: && ', '', c)
        c = re.sub(r' && :$', '', c)
        a = shlex.split(c)
        r = []
        i = 0
        while i < len(a):
            x = a[i]
            if x == '-Xlinker' and a[i + 1].startswith('--dependency-file='):
                i += 1
            elif x == '-o':
                r += ['-o', f'{OUT}/' + a[i + 1]]
                i += 1
            elif x.endswith('.o'):
                r.append(f'{OUT}/' + x)
            elif x.startswith('lib/') and '.so' in x:
                r.append(f'{OUT}/' + x)
            elif x.startswith('-Wl,-rpath,'):
                r.append(f'-Wl,-rpath,{OUT}/lib')
            else:
                r.append(x)
            i += 1
        name = r[r.index('-o') + 1]
        p = subprocess.run(r, capture_output=True, text=True, cwd=REF)
        if p.returncode == 0:
            print(f'link: {os.path.relpath(name, R)} ok')
        else:
            good = False
            errs = [l for l in p.stderr.splitlines() if re.search(r'error|undefined', l)]
            print(f'link: {os.path.relpath(name, R)} FAILED ({len(errs)} errors)')
            for l in errs[:15]:
                print('   ', l[:700])
    return good


if __name__ == '__main__':
    sys.exit(main())

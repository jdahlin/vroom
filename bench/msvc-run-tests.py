#!/usr/bin/env python3
"""Run programs of src/test/cxx/run (or another suite) natively on Windows: vpp builds each for
x86_64-pc-windows-msvc, MSVC's link.exe links it in the VM (bench/msvc-run-tests.ps1), it runs, its exit code is clang++ -O2's on Linux."""
import argparse, glob, os, subprocess, sys, tarfile, tempfile, time
from concurrent.futures import ThreadPoolExecutor

R = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SCP = ['-P', '2222', '-o', 'UserKnownHostsFile=' + os.path.expanduser('~/vm/winmsvc/run/known_hosts'), '-o', 'LogLevel=ERROR']


def main():
    a = argparse.ArgumentParser(description=__doc__)
    a.add_argument('-n', type=int, default=100)
    a.add_argument('-O', default='1')
    a.add_argument("-j", type=int, default=10)
    a.add_argument('--suite', default='cxx/run')
    a.add_argument('--ext', default='cpp')
    a.add_argument('--on-windows', action='store_true', help='compile on Windows too: vpp-self.exe in the VM (default: vpp on Linux)')
    a.add_argument('pattern', nargs='?', default='')
    o = a.parse_args()
    tests = sorted(glob.glob(f'{R}/src/test/{o.suite}/*{o.pattern}*.{o.ext}'))
    tests = [t for t in tests if not any(k in open(t, errors='replace').read() for k in ('__FILE__', 'assert', 'cxx-run-units', 'source_location', 'arm_neon.h', 'arm_acle.h', 'arm_sve.h'))]
    tests = tests[::max(1, len(tests) // o.n)]
    inc = [f'{R}/build/msvc-libcxx/v1', '/usr/lib/llvm-23/lib/clang/23/include'] + [f'{R}/build/msvc-win/{i}' for i in range(5)]
    flags = ['--target=x86_64-pc-windows-msvc', '-std=gnu++23', '-w', f'-O{o.O}', '-x', 'c++' if o.ext == 'cpp' else 'c', '-c']
    for i in inc:
        flags += ['-isystem', i]
    tmp = tempfile.mkdtemp(dir='/tmp/claude-1000')

    def one(t):
        n = os.path.basename(t).rsplit('.', 1)[0]
        r = subprocess.run([f'{R}/build/linux/src/vpp'] + flags + [t, '-o', f'{tmp}/{n}.obj'], capture_output=True)
        return n if r.returncode == 0 else None

    sources = {os.path.basename(t).rsplit('.', 1)[0]: t for t in tests}
    cxx = 'clang++' if o.ext == 'cpp' else 'clang'

    def expected(n):
        exe = f'{tmp}/{n}.ref'
        r = subprocess.run([cxx, '-O2', '-w', '-std=gnu++23', sources[n], '-o', exe], capture_output=True)
        if r.returncode:
            return n, None
        return n, subprocess.run([exe], capture_output=True, timeout=60).returncode

    started = time.time()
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
            open(f'{tmp}/sources.txt', 'w').write(''.join(f'{n} {os.path.relpath(sources[n], R)}\n' for n in built))
            tf.add(f'{tmp}/sources.txt', arcname='sources.txt')
        tf.add(f'{tmp}/expected.txt', arcname='expected.txt')
    vm = os.path.expanduser('~/vm/winmsvc')
    subprocess.run(['scp', '-q', *SCP, f'{tmp}/t.tgz', 'Administrator@127.0.0.1:/runtests.tgz'], check=True, cwd=vm)
    p = subprocess.run([f'{vm}/vm.sh', 'ssh', '& Z:\\bench\\msvc-run-tests.ps1' + (' -Compile' if o.on_windows else '')], cwd=vm, capture_output=True, text=True, timeout=3000)
    print(f'VM total {time.time() - started:.1f} s since start; ' + ', '.join(l for l in p.stdout.splitlines() if l.startswith('TIME')))
    lines = [l for l in p.stdout.splitlines() if l.startswith(('PASS', 'FAIL', 'LINK'))]
    counts = {k: sum(l.startswith(k) for l in lines) for k in ('PASS', 'FAIL', 'LINK')}
    for l in lines:
        if not l.startswith('PASS'):
            print(l)
    print(f'msvc-run-tests: {counts["PASS"]} pass, {counts["FAIL"]} fail, {counts["LINK"]} do not link (of {len(built)})')
    return 1 if counts['FAIL'] else 0


sys.exit(main())

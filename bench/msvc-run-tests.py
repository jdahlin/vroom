#!/usr/bin/env python3
"""Run programs of src/test/cxx/run (or another suite) natively on Windows: vpp builds each for
x86_64-pc-windows-msvc, MSVC's link.exe links it in the VM (bench/msvc-run-tests.ps1), it runs, exit 0 passes."""
import argparse, glob, os, subprocess, sys, tarfile, tempfile
from concurrent.futures import ThreadPoolExecutor

R = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SCP = ['-P', '2222', '-o', 'UserKnownHostsFile=' + os.path.expanduser('~/vm/winmsvc/run/known_hosts'), '-o', 'LogLevel=ERROR']


def main():
    a = argparse.ArgumentParser(description=__doc__)
    a.add_argument('-n', type=int, default=100)
    a.add_argument('-O', default='1')
    a.add_argument('-j', type=int, default=6)
    a.add_argument('--suite', default='cxx/run')
    a.add_argument('--ext', default='cpp')
    a.add_argument('pattern', nargs='?', default='')
    o = a.parse_args()
    tests = sorted(glob.glob(f'{R}/src/test/{o.suite}/*{o.pattern}*.{o.ext}'))
    tests = [t for t in tests if not any(k in open(t, errors='replace').read() for k in ('__FILE__', 'assert', 'source_location', 'arm_neon.h', 'arm_acle.h', 'arm_sve.h'))]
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

    with ThreadPoolExecutor(o.j) as ex:
        built = [n for n in ex.map(one, tests) if n]
    print(f'{len(built)} of {len(tests)} compile for the target')
    with tarfile.open(f'{tmp}/t.tgz', 'w:gz') as tf:
        for n in built:
            tf.add(f'{tmp}/{n}.obj', arcname=f'{n}.obj')
    vm = os.path.expanduser('~/vm/winmsvc')
    subprocess.run(['scp', '-q', *SCP, f'{tmp}/t.tgz', 'Administrator@127.0.0.1:/runtests.tgz'], check=True, cwd=vm)
    p = subprocess.run([f'{vm}/vm.sh', 'ssh', '& Z:\\bench\\msvc-run-tests.ps1'], cwd=vm, capture_output=True, text=True, timeout=3000)
    lines = [l for l in p.stdout.splitlines() if l.startswith(('PASS', 'FAIL', 'LINK'))]
    counts = {k: sum(l.startswith(k) for l in lines) for k in ('PASS', 'FAIL', 'LINK')}
    for l in lines:
        if not l.startswith('PASS'):
            print(l)
    print(f'msvc-run-tests: {counts["PASS"]} pass, {counts["FAIL"]} fail, {counts["LINK"]} do not link (of {len(built)})')
    return 1 if counts['FAIL'] else 0


sys.exit(main())

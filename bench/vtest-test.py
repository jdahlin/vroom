#!/usr/bin/env python3
"""vtest-test.py: vtest (compile, vlink, run in one process) on src/test/vtest.

  bench/vtest-test.py [--bin-dir DIR]

Each case's first line is `/* vtest: STATUS CODE */`, vtest's result for it
(src/bin/vtest/vtest.cpp): exit through exit(), a signal, a timeout, a compile
error.  Every case is built by one `vtest build` and run by one `vtest run`; x86-64 Linux hosts only (<2 s).
"""
import glob, os, shutil, subprocess, sys, tempfile
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
LINUX = sys.platform == 'linux'
BUILD = os.environ.get('VCC_BUILD') or os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), 'build', 'linux/src' if LINUX else 'src')

R = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BIN = os.environ.get('VCC_BIN') or BUILD
if '--bin-dir' in sys.argv:
    BIN = sys.argv[sys.argv.index('--bin-dir') + 1]

if os.uname().machine != 'x86_64' or sys.platform != 'linux':
    print('vtest-test: skipped (needs x86-64 Linux)'); sys.exit(0)
CC = shutil.which('clang') or shutil.which('gcc') or shutil.which('cc')
if not CC:
    sys.exit('vtest-test: no C compiler to locate libc and libm')
LIBS = [subprocess.run([CC, f'-print-file-name={l}'], capture_output=True, text=True).stdout.strip() for l in ('libm.so.6', 'libc.so.6')]
if not all(os.path.isabs(l) for l in LIBS):
    sys.exit(f'vtest-test: {CC} does not find libm.so.6 and libc.so.6: {LIBS}')
cases = sorted(glob.glob(f'{R}/src/test/vtest/*.c'))
want = {}
with tempfile.TemporaryDirectory(dir=BIN) as out:
    manifest = f'{out}/manifest'
    with open(manifest, 'w') as m:
        for c in cases:
            name = os.path.basename(c)[:-2]
            want[name] = open(c).readline().split('vtest:')[1].split('*/')[0].split()
            m.write('\x1f'.join([name, os.path.dirname(c), '--target=x86_64-linux-gnu', '-fPIE', '-O2', c]) + '\n')
    subprocess.run([f'{BIN}/vtest', 'build', manifest, '-d', f'{out}/o', '--link', LIBS[0],
                    '--link', LIBS[1]], check=True)
    subprocess.run([f'{BIN}/vtest', 'run', '-d', f'{out}/o', '--timeout', '500'], check=True)
    got = {}
    for line in open(f'{out}/o/results.tsv'):
        n, st, code = line.split()[:3]
        got[n] = [st, code]
    bad = 0
    for n, w in want.items():
        if got.get(n) != w:
            print(f'FAIL {n}: want {w}, got {got.get(n)}'); bad += 1
    if open(f'{out}/o/exit-libm.out').read() != 'hi 1.414214\n':
        print('FAIL exit-libm: output'); bad += 1
    if 'error' not in open(f'{out}/o/bad.err').read():
        print('FAIL bad: no diagnostic'); bad += 1
print(f'vtest-test: {len(want) - bad}/{len(want)} ok' if not bad else f'vtest-test: {bad} failed')
sys.exit(1 if bad else 0)

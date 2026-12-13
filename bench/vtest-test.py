#!/usr/bin/env python3
"""vtest-test.py: vtest (compile, vlink, run in one process) on src/test/vtest.

  bench/vtest-test.py [--bin-dir DIR]

Each case's first line is `/* vtest: STATUS CODE */`, vtest's result for it
(src/bin/vtest/vtest.cpp): exit through exit(), a signal, a timeout, a compile
error.  Every case is built by one `vtest build` and run by one `vtest run`; x86-64 Linux hosts only (<2 s).
"""
import glob, os, subprocess, sys, tempfile
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from hostenv import BUILD

R = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BIN = os.environ.get('VCC_BIN') or BUILD
if '--bin-dir' in sys.argv:
    BIN = sys.argv[sys.argv.index('--bin-dir') + 1]
LIB = '/usr/lib/x86_64-linux-gnu'

if os.uname().machine != 'x86_64' or sys.platform != 'linux':
    print('vtest-test: skipped (needs x86-64 Linux)'); sys.exit(0)
cases = sorted(glob.glob(f'{R}/src/test/vtest/*.c'))
want = {}
with tempfile.TemporaryDirectory(dir=os.path.join(BUILD, '..')) as out:
    manifest = f'{out}/manifest'
    with open(manifest, 'w') as m:
        for c in cases:
            name = os.path.basename(c)[:-2]
            want[name] = open(c).readline().split('vtest:')[1].split('*/')[0].split()
            m.write('\x1f'.join([name, os.path.dirname(c), '--target=x86_64-linux-gnu', '-fPIE', '-O2', c]) + '\n')
    subprocess.run([f'{BIN}/vtest', 'build', manifest, '-d', f'{out}/o', '--link', f'{LIB}/libm.so.6',
                    '--link', f'{LIB}/libc.so.6'], check=True)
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

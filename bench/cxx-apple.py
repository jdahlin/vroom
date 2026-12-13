#!/usr/bin/env python3
"""cxx-apple.py: arm64-apple-macos C++ built straight to VIR (-fvir-cxx=only).

Nothing here runs the code: each src/test/cxx/apple/*.cpp is compiled to
assembly at -O0 and -O2 with VIR's verifier and allocation check, and its
`// CHECK: SYMBOL: RE` (`CHECK-O2:` at -O2 only) lines must match the text of that function (RE a
Python regular expression, \\n between instructions).

    bench/cxx-apple.py [--bin-dir DIR]
"""
import argparse, glob, os, re, subprocess, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from hostenv import BUILD

R = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))


def main():
    p = argparse.ArgumentParser()
    p.add_argument('--bin-dir', default=BUILD)
    a = p.parse_args()
    tests = sorted(glob.glob(f'{R}/src/test/cxx/apple/*.cpp'))
    if not tests:
        sys.exit('cxx-apple: no tests found')
    bad = 0
    for t in tests:
        checks = re.findall(r'^// CHECK(-O2)?: (\S+): (.*?)\s*$', open(t).read(), re.M)
        prebuilt = re.findall(r'^// PREBUILT: (\S+)', open(t).read(), re.M)
        for level in ('-O0', '-O2'):
            c = subprocess.run(
                [f'{a.bin_dir}/vpp', '--target=arm64-apple-macos', '-x', 'c++',
                 '-std=c++20', level, '-w', '-nostdinc', '-fvir-cxx=only',
                 '-fvir-verify', '-fvir-check', '-fvir-report', '-S', '-o', '-', t],
                capture_output=True, text=True, timeout=60)
            where = f'{os.path.basename(t)} {level}'
            other = [l for l in c.stderr.splitlines() if not l.startswith('vir: ')]
            for symbol in prebuilt:
                # (-O2 inlines some of them away)
                if level == '-O0' and not re.search(rf'^vir: _?{re.escape(symbol)}\S*: prebuilt', c.stderr, re.M):
                    print(f'FAIL {where}: {symbol}: not prebuilt')
                    bad += 1
            if c.returncode or other:
                print(f'FAIL {where}: {chr(10).join(other)[:500]}')
                bad += 1
                continue
            for only, symbol, rx in checks:
                if only and level != '-O2':
                    continue
                m = re.search(rf'^{symbol}:\n(.*?)^Lfe\d+:', c.stdout, re.M | re.S)
                if not m or not re.search(rx, m[1]):
                    print(f'FAIL {where}: {symbol}: {rx}')
                    bad += 1
    print(f'{len(tests)} tests, {bad} failures')
    sys.exit(bad != 0)


main()

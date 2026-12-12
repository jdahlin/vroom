#!/usr/bin/env python3
"""Compare Microsoft record-layout claims with fixtures checked by MSVC and Clang."""
import argparse
import pathlib
import subprocess
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
TESTS = ROOT / 'src/test/cxx/layout-ms'


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--vpp', type=pathlib.Path, default=ROOT / 'build/linux/src/vpp')
    p.add_argument('--compiler', default='/usr/lib/llvm-23/bin/clang++')
    args = p.parse_args()
    failed = False
    for fixture in sorted(TESTS.glob('*.cpp')):
        expected = []
        current = None
        for line in fixture.read_text().splitlines():
            if line.startswith('// UNSUPPORTED: '):
                current = None
                expected.append('unsupported\t' + line.removeprefix('// UNSUPPORTED: '))
            if not line.startswith('// LAYOUT: '):
                continue
            parts = line.removeprefix('// LAYOUT: ').split()
            if parts[0] == 'record' and len(parts) == 4:
                current = parts[1]
                expected.append('\t'.join(parts))
            elif parts[0] == 'field' and len(parts) == 4 and parts[1] == current:
                expected.append('\t'.join(('field', parts[3], parts[2])))
            else:
                raise SystemExit(f'{fixture}: malformed layout annotation: {line}')
        if not expected:
            raise SystemExit(f'{fixture}: no layout annotations')
        cmd = [str(args.vpp), '-x', 'c++', '-std=c++20', '-fsyntax-only',
               '-fcxx-dump=microsoft-layout-claims', str(fixture)]
        got = subprocess.run(cmd, text=True, capture_output=True)
        oracle = subprocess.run([args.compiler, '-target', 'x86_64-pc-windows-msvc',
                                 '-std=c++20', '-fsyntax-only', str(fixture)],
                                text=True, capture_output=True)
        if got.returncode or got.stdout.splitlines() != expected or oracle.returncode:
            print(f'FAIL {fixture.name}\nexpected: {expected}\ngot: {got.stdout}'
                  f'vpp stderr: {got.stderr}\nclang stderr: {oracle.stderr}')
            failed = True
        else:
            # In MSVC syntax-only mode these same assertions exercise the
            # published class size and member offsets, rather than a dump alone.
            target = subprocess.run([str(args.vpp), '--target=x86_64-pc-windows-msvc',
                                     '-x', 'c++', '-std=c++20', '-fsyntax-only',
                                     str(fixture)], text=True, capture_output=True)
            refuses = any(line.startswith('unsupported\t') for line in expected)
            if refuses:
                ok = target.returncode != 0 and '[impl.msvc.layout]' in target.stderr
            else:
                ok = target.returncode == 0 and not target.stderr
            if not ok:
                print(f'FAIL {fixture.name}: MSVC target: {target.stderr}')
                failed = True
            else:
                print(f'ok {fixture.name}: {len(expected)} layout claims')
    return int(failed)


if __name__ == '__main__':
    sys.exit(main())

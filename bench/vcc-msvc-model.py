#!/usr/bin/env python3
"""Check MSVC x64 C data-model syntax analysis and reject object output."""
import argparse
import pathlib
import subprocess
import tempfile

ROOT = pathlib.Path(__file__).resolve().parent.parent
SOURCE = ROOT / 'src/test/msvc-interop/datamodel.c'


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--vpp', default=str(ROOT / 'build/linux/src/vpp'))
    p.add_argument('--compiler', default='/usr/lib/llvm-23/bin/clang')
    args = p.parse_args()
    triple = 'x86_64-pc-windows-msvc'
    flags = ['-x', 'c', '-std=c17']
    oracle = subprocess.run([args.compiler, '--target=' + triple,
                             '-fms-compatibility-version=19.52.37032', *flags,
                             '-fsyntax-only', str(SOURCE)], text=True, capture_output=True)
    if oracle.returncode:
        raise SystemExit(oracle.stderr)
    for target in (['--target=' + triple], ['-target', triple]):
        result = subprocess.run([args.vpp, *target, *flags, '-fsyntax-only', str(SOURCE)],
                                text=True, capture_output=True)
        if result.returncode or result.stderr:
            raise SystemExit(f'MSVC C model rejected: {result.stderr}')
        with tempfile.TemporaryDirectory(prefix='c-msvc-') as name:
            obj = pathlib.Path(name) / 'test.obj'
            result = subprocess.run([args.vpp, *target, *flags, '-c', str(SOURCE),
                                     '-o', str(obj)], text=True, capture_output=True)
            if result.returncode == 0 or obj.exists() or 'only syntax' not in result.stderr:
                raise SystemExit('MSVC C object generation was not refused')
    print('vcc-msvc-model: MSVC C data-model assertions pass; object emission refused')


if __name__ == '__main__':
    main()

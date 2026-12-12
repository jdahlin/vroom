#!/usr/bin/env python3
"""Check Windows x64 C++ data-model analysis and reject object emission."""
import argparse
import pathlib
import subprocess
import tempfile

ROOT = pathlib.Path(__file__).resolve().parent.parent
SOURCE = ROOT / 'src/test/cxx/target/win64-llp64.cpp'


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--vpp', default=str(ROOT / 'build/linux/src/vpp'))
    p.add_argument('--compiler', default='/usr/lib/llvm-23/bin/clang++')
    args = p.parse_args()
    target = '--target=x86_64-w64-mingw32'
    flags = [target, '-x', 'c++', '-std=c++20']
    oracle = subprocess.run([args.compiler, *flags, '-fsyntax-only', str(SOURCE)],
                            text=True, capture_output=True)
    if oracle.returncode:
        raise SystemExit(oracle.stderr)
    result = subprocess.run([args.vpp, *flags, '-fsyntax-only', '-fcxx-dump=analysis',
                             str(SOURCE)], text=True, capture_output=True)
    lines = result.stdout.splitlines()
    if (result.returncode or result.stderr or not lines or
            any(not line.endswith(' well-formed') for line in lines)):
        raise SystemExit(f'Windows x64 analysis failed:\n{result.stdout}\n{result.stderr}')
    names = ('__SIZE_TYPE__', '__PTRDIFF_TYPE__', '__SIZEOF_LONG__',
             '__SIZEOF_POINTER__', '__LDBL_MANT_DIG__', '__WCHAR_WIDTH__')
    def macros(compiler):
        proc = subprocess.run([compiler, *flags, '-dM', '-E', '-'], input='', text=True,
                              capture_output=True, check=True)
        definitions = {}
        for line in proc.stdout.splitlines():
            if line.startswith('#define '):
                key, _, value = line[8:].partition(' ')
                if key in names:
                    definitions[key] = value
        return definitions
    got, expected = macros(args.vpp), macros(args.compiler)
    if set(expected) != set(names) or got != expected:
        raise SystemExit(f'Windows x64 macros differ: vpp {got}; clang {expected}')
    with tempfile.TemporaryDirectory(prefix='cxx-win64-') as name:
        obj = pathlib.Path(name) / 'test.obj'
        result = subprocess.run([args.vpp, *flags, '-c', str(SOURCE), '-o', str(obj)],
                                text=True, capture_output=True)
        if result.returncode == 0 or obj.exists() or 'not compiled for this target' not in result.stderr:
            raise SystemExit('Windows C++ object generation was not refused')
    # Microsoft x64 has the same LLP64 types, with binary64 long double.
    triple = 'x86_64-pc-windows-msvc'
    for target_args in (['--target=' + triple], ['-target', triple]):
        flags = [*target_args, '-x', 'c++', '-std=c++20']
        result = subprocess.run([args.vpp, *flags, '-fsyntax-only', '-fcxx-dump=analysis',
                                 str(SOURCE)], text=True, capture_output=True)
        claims = result.stdout.splitlines()
        if (result.returncode or result.stderr or not claims or
                any(not line.endswith(' well-formed') for line in claims)):
            raise SystemExit(f'MSVC x64 analysis failed: {result.stdout}\n{result.stderr}')
        with tempfile.TemporaryDirectory(prefix='cxx-msvc-') as name:
            obj = pathlib.Path(name) / 'test.obj'
            result = subprocess.run([args.vpp, *flags, '-c', str(SOURCE), '-o', str(obj)],
                                    text=True, capture_output=True)
            if result.returncode == 0 or obj.exists() or 'only C++ syntax' not in result.stderr:
                raise SystemExit('MSVC object generation was not refused')
    oracle = subprocess.run([args.compiler, '--target=' + triple,
                             '-fms-compatibility-version=19.52.37032', '-std=c++20',
                             '-fsyntax-only', str(SOURCE)], text=True, capture_output=True)
    if oracle.returncode:
        raise SystemExit(oracle.stderr)
    print(f'cxx-win64-model: {len(lines)} MinGW and {len(claims)} MSVC declarations; '
          f'{len(names)} macros agree; object emission refused')


if __name__ == '__main__':
    main()

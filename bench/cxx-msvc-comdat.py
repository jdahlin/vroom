#!/usr/bin/env python3
"""selectany variables of the x86_64-pc-windows-msvc target are COMDATs (src/test/cxx/target/msvc-selectany.cpp): -S puts each in a discard section"""
import argparse
import pathlib
import re
import subprocess

ROOT = pathlib.Path(__file__).resolve().parent.parent
SOURCE = ROOT / 'src/test/cxx/target/msvc-selectany.cpp'


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--vpp', default=str(ROOT / 'build/linux/src/vpp'))
    args = p.parse_args()
    r = subprocess.run([args.vpp, '--target=x86_64-pc-windows-msvc', '-x', 'c++', '-fms-extensions', '-S',
                        str(SOURCE), '-o', '-'], text=True, capture_output=True)
    if r.returncode:
        raise SystemExit(r.stderr)
    for name in ('zero', 'five', 'seven'):
        mangled = f'?{name}@@3H' + ('B' if name == 'seven' else 'A')
        if not re.search(r'\.section\t"[^"]*\$' + re.escape(mangled) + r'",[^\n]*,discard,"' + re.escape(mangled) + '"', r.stdout):
            raise SystemExit(f'{name}: not in a discard (COMDAT) section:\n{r.stdout}')
    print('msvc selectany: 3 COMDATs')
    cast = ROOT / 'src/test/cxx/target/msvc-pointer-to-small-int.cpp'
    for target, rejected in (('x86_64-pc-windows-msvc', False), ('x86_64-linux-gnu', True)):
        r = subprocess.run([args.vpp, f'--target={target}', '-x', 'c++', '-fsyntax-only', str(cast)], text=True, capture_output=True)
        # (an error exit is 1; a crash is not the rejection, and the message is the cast's)
        diagnosed = r.returncode == 1 and 'integral type large enough' in r.stderr
        if rejected != diagnosed or (not rejected and r.returncode):
            raise SystemExit(f'{target}: a pointer cast to a smaller integer should be {"an error" if rejected else "accepted"}:\n{r.stderr}')
    nul = ROOT / 'src/test/cxx/target/msvc-nullptr-to-small-int.cpp'
    for target in ('x86_64-pc-windows-msvc', 'x86_64-linux-gnu'):
        r = subprocess.run([args.vpp, f'--target={target}', '-x', 'c++', '-fsyntax-only', str(nul)], text=True, capture_output=True)
        if r.returncode != 1 or 'integral type large enough' not in r.stderr:
            raise SystemExit(f'{target}: reinterpret_cast<short>(nullptr) should be an error:\n{r.stderr}')
    print('msvc pointer casts: ok')


main()

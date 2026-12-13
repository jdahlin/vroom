#!/usr/bin/env python3
"""C++ exceptions between vcc-built code (x86_64-pc-windows-msvc) and cl.exe's.

src/test/msvc-interop-cxx: thrower.cpp by vpp -fexceptions at -O0..-O3, catcher.cpp
(try/catch of int, a struct, an enum and a double) by cl /EHsc, linked by cl, run on
the Windows VM (vm.sh ssh; the checkout is Z:\\ there).  doc/PLAN-msvc.md EW1.
frame.cpp (EW2): a vcc frame with destructors between cl.exe's throw and its catch; the
destructors run, innermost first (libvccrt.a's __vccxx_handler and _Unwind_Resume).
"""
import argparse
import os
import pathlib
import subprocess

ROOT = pathlib.Path(__file__).resolve().parent.parent
SOURCES = ROOT / 'src/test/msvc-interop-cxx'


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--guest-root', default='Z:', help='the checkout as the guest sees it')
    p.add_argument('--vm', type=pathlib.Path, default=pathlib.Path.home() / 'vm/winmsvc/vm.sh')
    p.add_argument('--vpp', type=pathlib.Path, default=ROOT / 'build/linux/src/vpp')
    args = p.parse_args()
    out = ROOT / 'build/msvc-throw'
    out.mkdir(parents=True, exist_ok=True)
    guest = args.guest_root.rstrip('\\/') + '\\build\\msvc-throw'
    runtime = out / 'vccrt'
    env = dict(os.environ, VCC_BIN=str(args.vpp.parent),
               CC=str(args.vpp) + ' --target=x86_64-pc-windows-msvc -resource-dir=/usr/lib/llvm-23/lib/clang/23')
    subprocess.run(['sh', str(ROOT / 'src/runtime/build.sh'), str(runtime)], env=env, check=True,
                   stdout=subprocess.DEVNULL)
    lines = ['@echo off',
             'call "C:\\Program Files (x86)\\Microsoft Visual Studio\\18\\BuildTools\\VC\\Auxiliary\\Build\\vcvars64.bat" >nul',
             'if errorlevel 1 exit /b 1',
             'set "d=%TEMP%\\msvc-throw"', 'mkdir "%d%" 2>nul']
    for level in '0123':
        subprocess.run([str(args.vpp), '--target=x86_64-pc-windows-msvc', '-x', 'c++',
                        '-std=c++20', '-fexceptions', '-O' + level, '-c',
                        str(SOURCES / 'thrower.cpp'), '-o', str(out / ('thrower-' + level + '.obj'))],
                       check=True)
        lines.append('cl /nologo /EHsc /Fo"%d%\\catcher.obj" /Fe"%d%\\t.exe" "' + args.guest_root +
                     '\\src\\test\\msvc-interop-cxx\\catcher.cpp" "' + guest + '\\thrower-' + level +
                     '.obj" /link "' + guest + '\\vccrt\\libvccrt.a" || exit /b 1')
        lines.append('"%d%\\t.exe" || exit /b 1')
        lines.append('echo ok -O' + level)
        subprocess.run([str(args.vpp), '--target=x86_64-pc-windows-msvc', '-x', 'c++',
                        '-std=c++20', '-fexceptions', '-O' + level, '-c',
                        str(SOURCES / 'frame.cpp'), '-o', str(out / ('frame-' + level + '.obj'))],
                       check=True)
        lines.append('cl /nologo /EHsc /Fo"%d%\\main.obj" /Fe"%d%\\f.exe" "' + args.guest_root +
                     '\\src\\test\\msvc-interop-cxx\\frame-main.cpp" "' + guest + '\\frame-' + level +
                     '.obj" /link "' + guest + '\\vccrt\\libvccrt.a" || exit /b 1')
        lines.append('"%d%\\f.exe" || exit /b 1')
        lines.append('echo ok frame -O' + level)
    (out / 'test.cmd').write_text('\r\n'.join(lines) + '\r\n')
    subprocess.run([str(args.vm), 'ssh', 'cmd /c "' + guest + '\\test.cmd"'], check=True, timeout=300)


if __name__ == '__main__':
    main()

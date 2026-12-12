#!/usr/bin/env python3
"""Check C object interoperability with MSVC on a running Windows VM.

The VM must expose --share as --guest-share through virtiofs, and vm.sh ssh
must reach an administrator session with MSVC Build Tools 18 installed.
For example, when the VM shares a checkout as Z:

  bench/vcc-msvc-interop.py --share /path/to/checkout/work --guest-share 'Z:\\work'

vcc builds headerless MinGW COFF objects on the host. MSVC compiles the same
C interfaces, links each compiler's caller to the other's provider, and runs
both executables natively, including variadic calls and aggregate returns. This tests the shared Windows x64 calling convention;
it does not assert MSVC target, CRT, or C++ ABI support.
"""
import argparse
import pathlib
import shutil
import subprocess
import tempfile

ROOT = pathlib.Path(__file__).resolve().parent.parent
SOURCES = ROOT / 'src/test/msvc-interop'


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--share', required=True, type=pathlib.Path,
                   help='host directory visible at --guest-share')
    p.add_argument('--guest-share', required=True, help='guest path of --share')
    p.add_argument('--vm', type=pathlib.Path, default=pathlib.Path.home() / 'vm/winmsvc/vm.sh')
    p.add_argument('--vpp', type=pathlib.Path, default=ROOT / 'build/linux/src/vpp')
    p.add_argument('-O', choices=['0', '1', '2', '3'], action='append', dest='levels')
    args = p.parse_args()
    if any(c in args.guest_share for c in '"%&|^<>'):
        p.error('--guest-share contains a cmd.exe metacharacter')
    levels = list(dict.fromkeys(args.levels or ['0', '1', '2', '3']))
    with tempfile.TemporaryDirectory(prefix='vcc-msvc-interop-', dir=args.share) as name:
        shared = pathlib.Path(name)
        guest = args.guest_share.rstrip('\\/') + '\\' + shared.name
        for source in SOURCES.glob('*.c'):
            shutil.copyfile(source, shared / source.name)
        for level in levels:
            for stem in ('caller', 'provider'):
                cmd = [str(args.vpp), '--target=x86_64-w64-mingw32', '-nostdinc',
                       '-O' + level, '-c', str(SOURCES / (stem + '.c')),
                       '-o', str(shared / (stem + '-vcc-' + level + '.obj'))]
                subprocess.run(cmd, check=True)
        # Objects and executables go in the guest's own temporary directory:
        # cl cannot write an object through every virtiofs configuration.
        lines = ['@echo off',
                 'call "C:\\Program Files (x86)\\Microsoft Visual Studio\\18\\BuildTools\\VC\\Auxiliary\\Build\\vcvars64.bat" >nul',
                 'if errorlevel 1 exit /b 1',
                 'set "tmpdir=%TEMP%\\' + shared.name + '"',
                 'mkdir "%tmpdir%" || exit /b 1']
        for stem in ('main', 'caller', 'provider'):
            lines.append('cl /nologo /c /Fo"%tmpdir%\\' + stem + '.obj" "' +
                         guest + '\\' + stem + '.c" || goto fail')
        for level in levels:
            for direction, objs in (
                ('provider', ['%tmpdir%\\main.obj', '%tmpdir%\\caller.obj',
                              guest + '\\provider-vcc-' + level + '.obj']),
                ('caller', ['%tmpdir%\\main.obj', guest + '\\caller-vcc-' + level + '.obj',
                            '%tmpdir%\\provider.obj'])):
                exe = '%tmpdir%\\' + direction + '-' + level + '.exe'
                lines.append('cl /nologo /Fe"' + exe + '" ' +
                             ' '.join('"' + obj + '"' for obj in objs) + ' || goto fail')
                lines.append('"' + exe + '" || goto fail')
                lines.append('echo ok ' + direction + ' -O' + level)
        lines += ['rmdir /s /q "%tmpdir%"', 'exit /b 0', ':fail',
                  'rmdir /s /q "%tmpdir%"', 'exit /b 1']
        (shared / 'test.cmd').write_text('\r\n'.join(lines) + '\r\n')
        subprocess.run([str(args.vm), 'ssh', 'cmd /c "' + guest + '\\test.cmd"'],
                       check=True, timeout=120)


if __name__ == '__main__':
    main()

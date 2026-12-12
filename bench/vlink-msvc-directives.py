#!/usr/bin/env python3
"""Check MSVC COFF /MERGE directives against the Windows PE linker."""
import argparse
import pathlib
import subprocess
import tempfile

ROOT = pathlib.Path(__file__).resolve().parent.parent


def run(cmd, **kwargs):
    return subprocess.run(cmd, text=True, capture_output=True, **kwargs)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--vlink', default=str(ROOT / 'build/linux/src/vlink'))
    parser.add_argument('--clang', default='/usr/lib/llvm-23/bin/clang')
    parser.add_argument('--readobj', default='/usr/lib/llvm-23/bin/llvm-readobj')
    parser.add_argument('--lld', default='/usr/lib/llvm-23/bin/ld.lld')
    parser.add_argument('--ar', default='/usr/lib/llvm-23/bin/llvm-ar')
    parser.add_argument('--nm', default='/usr/lib/llvm-23/bin/llvm-nm')
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix='vlink-msvc-') as name:
        d = pathlib.Path(name)
        asm = d / 'test.s'
        obj = d / 'test.obj'
        exe = d / 'test.exe'
        for directive, success in [('/MERGE:.rtc=.rdata', True),
                                   ('/MERGE:.rtc=.mid /MERGE:.mid=.rdata', True),
                                   ('/MERGE:.rtc=.mid /MERGE:.mid=.rtc', False),
                                   ('/MERGE:.rtc=', False)]:
            asm.write_text('.text\n.globl entry\nentry: xorl %eax,%eax\n retq\n'
                           '.section .rtc$A,"dr"\n.byte 1,2,3,4\n'
                           '.section .drectve,"yn"\n.ascii " ' + directive + '"\n')
            result = run([args.clang, '-target', 'x86_64-pc-windows-msvc', '-c',
                          str(asm), '-o', str(obj)])
            if result.returncode:
                raise SystemExit(result.stderr)
            result = run([args.vlink, '-m', 'i386pep', '-e', 'entry', '-o', str(exe), str(obj)])
            if (result.returncode == 0) != success:
                raise SystemExit(f'{directive}: unexpected result: {result.stderr}')
            if success:
                sections = run([args.readobj, '--sections', str(exe)], check=True).stdout
                if 'Name: .rtc ' in sections or 'Name: .mid ' in sections or 'Name: .rdata ' not in sections:
                    raise SystemExit(f'{directive}: wrong output sections')
                if b'\x01\x02\x03\x04' not in exe.read_bytes():
                    raise SystemExit(f'{directive}: merged bytes missing')
            if directive == '/MERGE:.rtc=.rdata':
                ref = d / 'reference.exe'
                common = ['-m', 'i386pep', '--no-insert-timestamp', '-e', 'entry']
                for linker, output in ((args.lld, ref), (args.vlink, exe)):
                    result = run([linker, *common, '-o', str(output), str(obj)])
                    if result.returncode:
                        raise SystemExit(result.stderr)
                if ref.read_bytes() != exe.read_bytes():
                    raise SystemExit(f'{directive}: output differs from ld.lld')
            print('ok', directive)
        asm.write_text('.text\n.globl needed\nneeded: retq\n')
        subprocess.run([args.clang, '-target', 'x86_64-pc-windows-msvc', '-c',
                        str(asm), '-o', str(obj)], check=True)
        lib = d / 'foo.lib'
        subprocess.run([args.ar, 'rcs', str(lib), str(obj)], check=True)
        for directive, explicit, success in [
                ('/DEFAULTLIB:foo', False, True),
                ('/DEFAULTLIB:foo /DISALLOWLIB:FOO.LIB', False, False),
                ('/DISALLOWLIB:foo /DEFAULTLIB:foo', False, False),
                ('/DEFAULTLIB:foo /NODEFAULTLIB', False, False),
                ('/DEFAULTLIB:foo /DISALLOWLIB:foo', True, True)]:
            asm.write_text('.text\n.globl entry\nentry: callq needed\n retq\n'
                           '.section .drectve,"yn"\n.ascii " ' + directive + '"\n')
            subprocess.run([args.clang, '-target', 'x86_64-pc-windows-msvc', '-c',
                            str(asm), '-o', str(obj)], check=True)
            cmd = [args.vlink, '-m', 'i386pep', '-e', 'entry', '-L' + str(d),
                   '-o', str(exe), str(obj)]
            if explicit:
                cmd.append(str(lib))
            result = run(cmd)
            if (result.returncode == 0) != success:
                raise SystemExit(f'{directive}: unexpected result: {result.stderr}')
            print('ok', directive, 'explicit' if explicit else '')
        asm.write_text('.text\n.globl entry\nentry: xorl %eax,%eax\n retq\n'
                       '.data\n.quad __enclave_config\n')
        subprocess.run([args.clang, '-target', 'x86_64-pc-windows-msvc', '-c',
                        str(asm), '-o', str(obj)], check=True)
        result = run([args.vlink, '-m', 'i386pep', '-e', 'entry', '-o', str(exe), str(obj)])
        if result.returncode:
            raise SystemExit(result.stderr)
        symbols = run([args.nm, str(exe)], check=True).stdout
        if '00000000 A __enclave_config' not in symbols:
            raise SystemExit('missing zero-valued __enclave_config fallback')
        print('ok __enclave_config fallback')


if __name__ == '__main__':
    main()

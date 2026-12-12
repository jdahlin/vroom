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


if __name__ == '__main__':
    main()

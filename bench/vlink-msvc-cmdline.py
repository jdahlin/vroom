#!/usr/bin/env python3
"""vlink in link.exe mode (/OUT:, /SUBSYSTEM:, ... @file.rsp) on small MSVC-target objects, no Windows needed.

Each case links with vlink and with lld-link (the reference for link.exe's command line) and checks the
effect of the option (subsystem, stack, entry, map, /FORCE:UNRESOLVED, /DEFAULTLIB, /NODEFAULTLIB, /LIBPATH, /DLL + /IMPLIB, /MERGE).
"""
import argparse
import pathlib
import subprocess
import sys
import tempfile

ROOT = pathlib.Path(__file__).resolve().parent.parent
LLVM = '/usr/lib/llvm-23/bin'


def run(cmd, **kw):
    return subprocess.run(cmd, text=True, capture_output=True, **kw)


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('--vlink', default=str(ROOT / 'build/linux/src/vlink'))
    ap.add_argument('--llvm', default=LLVM)
    args = ap.parse_args()
    clang, readobj, lld, ar = (f'{args.llvm}/{n}' for n in ('clang', 'llvm-readobj', 'lld-link', 'llvm-ar'))
    failures = []

    def check(ok, what):
        print('ok  ' if ok else 'FAIL', what)
        if not ok:
            failures.append(what)

    with tempfile.TemporaryDirectory(prefix='vlink-msvc-cmd-', dir=ROOT / 'build') as name:
        d = pathlib.Path(name)

        def asm(text, out):
            (d / (out + '.s')).write_text(text)
            r = run([clang, '-target', 'x86_64-pc-windows-msvc', '-c', str(d / (out + '.s')), '-o', str(d / out)])
            if r.returncode:
                sys.exit(r.stderr)
            return str(d / out)

        main_obj = asm('.text\n.globl mainCRTStartup\nmainCRTStartup: call helper\n xorl %eax,%eax\n retq\n'
                       '.globl helper\nhelper: retq\n'
                       '.section .rtc$A,"dr"\n.byte 1,2,3,4\n', 'main.obj')
        undef_obj = asm('.text\n.globl mainCRTStartup\nmainCRTStartup: call missing\n retq\n', 'undef.obj')
        lib_src = asm('.text\n.globl fromlib\nfromlib: retq\n', 'lib1.obj')
        use_lib = asm('.text\n.globl mainCRTStartup\nmainCRTStartup: call fromlib\n retq\n', 'uselib.obj')
        (d / 'libs').mkdir()
        r = run([ar, 'crs', str(d / 'libs' / 'mylib.Lib'), lib_src])
        if r.returncode:
            sys.exit(r.stderr)
        dirlib = asm('.text\n.globl mainCRTStartup\nmainCRTStartup: retq\n'
                     '.section .drectve,"yn"\n.ascii " /DEFAULTLIB:mylib.lib"\n', 'dirlib.obj')

        def link(linker, out, *opts):
            return run([linker, '/nologo', f'/OUT:{d / out}', *opts])

        def sections(exe):
            return run([readobj, '--sections', str(exe)], check=True).stdout

        def headers(exe):
            return run([readobj, '--file-headers', str(exe)], check=True).stdout

        # each of these links, and lld-link's accepts the same command line
        same = ['/BREPRO', '/SUBSYSTEM:CONSOLE', '/ENTRY:mainCRTStartup']
        for tag, extra in (('plain', []), ('stack', ['/STACK:2097152,8192']), ('gc', ['/OPT:REF', '/OPT:ICF']),
                           ('merge', ['/MERGE:.rtc=.rdata']), ('debug', ['/DEBUG']), ('fixed', ['/FIXED', '/BASE:0x400000'])):
            a = link(args.vlink, f'v-{tag}.exe', *same, *extra, main_obj)
            b = link(lld, f'l-{tag}.exe', *same, *extra, '/timestamp:0', main_obj)
            check(a.returncode == 0 and b.returncode == 0, f'{tag}: links with vlink and lld-link: {a.stderr}{b.stderr}')
        sec = sections(d / 'v-merge.exe')
        check('Name: .rtc ' not in sec and b'\x01\x02\x03\x04' in (d / 'v-merge.exe').read_bytes(), '/MERGE:.rtc=.rdata')

        # options with an observable effect
        r = link(args.vlink, 'sub.exe', '/SUBSYSTEM:WINDOWS,6.00', '/ENTRY:mainCRTStartup', '/STACK:4194304', main_obj)
        h = headers(d / 'sub.exe')
        check(r.returncode == 0 and 'Subsystem: IMAGE_SUBSYSTEM_WINDOWS_GUI' in h and 'SizeOfStackReserve: 4194304' in h,
              '/SUBSYSTEM:WINDOWS,6.00 /STACK:4194304')
        check(link(args.vlink, 'bad.exe', '/SUBSYSTEM:NOPE', main_obj).returncode != 0, 'unknown subsystem is an error')
        r = link(args.vlink, 'map.exe', f'/MAP:{d / "m.map"}', main_obj)
        check(r.returncode == 0 and (d / 'm.map').exists(), '/MAP:')
        check(link(args.vlink, 'u.exe', undef_obj).returncode != 0, 'undefined symbol is an error')
        r = link(args.vlink, 'u.exe', '/FORCE:UNRESOLVED', undef_obj)
        check(r.returncode == 0 and 'missing' in r.stderr and (d / 'u.exe').exists(), '/FORCE:UNRESOLVED warns and links')
        r = link(args.vlink, 'lp.exe', f'/LIBPATH:{d / "libs"}', use_lib, 'mylib.lib')
        check(r.returncode == 0, '/LIBPATH finds mylib.Lib as mylib.lib: ' + r.stderr)
        r = link(args.vlink, 'dl.exe', f'/LIBPATH:{d / "libs"}', dirlib)
        check(r.returncode == 0, 'a .drectve /DEFAULTLIB is searched in /LIBPATH: ' + r.stderr)
        r = link(args.vlink, 'dl2.exe', f'/LIBPATH:{d / "libs"}', '/DEFAULTLIB:mylib', use_lib)
        check(r.returncode == 0, '/DEFAULTLIB: on the command line: ' + r.stderr)
        r = link(args.vlink, 'nd.exe', f'/LIBPATH:{d / "libs"}', '/NODEFAULTLIB', use_lib)
        check(r.returncode != 0, '/NODEFAULTLIB leaves fromlib undefined')
        r = link(args.vlink, 'dll.dll', '/DLL', f'/IMPLIB:{d / "x.lib"}', '/NOENTRY', '/EXPORT:helper', main_obj)
        check(r.returncode == 0 and (d / 'x.lib').exists() and 'IMAGE_FILE_DLL' in headers(d / 'dll.dll'),
              '/DLL /IMPLIB: /EXPORT:')
        (d / 'a.rsp').write_text(f'/SUBSYSTEM:CONSOLE\n/ENTRY:mainCRTStartup\n"{main_obj}"\n')
        r = run([args.vlink, '/nologo', f'/OUT:{d / "rsp.exe"}', f'@{d / "a.rsp"}'])
        check(r.returncode == 0 and (d / 'rsp.exe').exists(), '@file.rsp')
        check(run([args.vlink, '/nologo', f'/OUT:{d / "e.exe"}', '/MACHINE:ARM64', main_obj]).returncode != 0,
              '/MACHINE:ARM64 is refused')
        # corrupt input fails cleanly (bench/vlink-pe-bad.py has the full set, in MinGW mode)
        data = pathlib.Path(main_obj).read_bytes()
        for tag, blob in (('trunc', data[:len(data) // 2]), ('junk', bytes(range(256)) * 4), ('empty', b'')):
            (d / f'bad-{tag}.obj').write_bytes(blob)
            r = link(args.vlink, f'bad-{tag}.exe', f'{d}/bad-{tag}.obj')
            check(r.returncode == 1 and 'vlink: error' in r.stderr, f'corrupt object ({tag}) is an error, not a crash: rc {r.returncode}')
        check(link(args.vlink, 'nofile.exe', '@' + str(d / 'missing.rsp'), main_obj).returncode != 0, 'missing response file')

        # vtest --msvc: compile and link in one process, vlink through ld::ld_main
        vtest = pathlib.Path(args.vlink).with_name('vtest')
        if vtest.exists():
            (d / 'vt.c').write_text('int mainCRTStartup(void){return 3;}\n')
            (d / 'vt.txt').write_text(f'vt\x1f{d}\x1f--target=x86_64-pc-windows-msvc\x1f-ffreestanding\x1fvt.c\n')
            r = run([str(vtest), 'build', str(d / 'vt.txt'), '-d', str(d / 'vt-out'), '--msvc', '-j', '1'])
            tsv = (d / 'vt-out' / 'build.tsv').read_text() if (d / 'vt-out' / 'build.tsv').exists() else ''
            exe = d / 'vt-out' / 'vt.exe'
            check(r.returncode == 0 and tsv.startswith('vt\tbuilt') and exe.exists() and exe.read_bytes()[:2] == b'MZ',
                  'vtest build --msvc: a PE image, one process: ' + tsv + r.stderr)
    if failures:
        sys.exit(f'{len(failures)} failed')


main()

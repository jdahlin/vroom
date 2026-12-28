#!/usr/bin/env python3
"""msvc-self.py: vcc compiled by vcc for x86_64-pc-windows-msvc, linked by MSVC's link.exe, tested on Windows.

  src/scripts/msvc-self.py [--sources] [--tests] [-j N] [--vm PATH/vm.sh]

Needs the Windows VM (vm.sh ssh reaches an administrator session with MSVC Build Tools), the MSVC and UCRT
headers exported to build/msvc-win/ (src/scripts/msvc-export-headers.sh) and libc++'s to build/msvc-libcxx/v1.
Everything is compiled here, on Linux, by v++ --target=x86_64-pc-windows-msvc; only linking and running
happen in the VM.

  --sources  all of v++'s sources (src/print-sources.cmake, from sources.cmake), linked into vxx-self.exe (src/scripts/msvc-link-self.ps1)
  --vlink DIR  link on Linux with vlink (link.exe's command line) against the SDK and CRT libraries copied
             to DIR (build/msvc-sdk: ucrt, kernel32, msvcrt, ... .lib), and run the images in the VM
             (src/scripts/msvc-run-exes.ps1) instead of linking there with link.exe
  --tests    the unit tests of src/test/common and src/test/port, each linked and run (src/scripts/msvc-unit-tests.ps1)
"""
import argparse
import concurrent.futures
import os
import re
import shutil
import subprocess
import sys
import tempfile



def clang_include():
    return os.environ.get('MSVC_CLANG_INCLUDE', '/usr/lib/llvm-23/lib/clang/23/include')


def system_includes(root):
    """the include directories of the MSVC target (the MSVC and Windows SDK headers exported to
    build/msvc-win/N, vcvars' INCLUDE order; libc++ and clang's headers beside them)"""
    win = f'{root}/build/msvc-win'
    numbered = sorted((d for d in os.listdir(win) if d.isdigit()), key=int) if os.path.isdir(win) else []
    return [f'{root}/build/msvc-libcxx/v1', clang_include()] + [f'{win}/{d}' for d in numbered]

R = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
SRC = f'{R}/src'
SCP = ['-P', '2222', '-o', 'UserKnownHostsFile=run/known_hosts', '-o', 'LogLevel=ERROR']


def sources():
    """v++'s sources, as the build lists them"""
    listing = subprocess.run(['cmake', '-P', f'{SRC}/print-sources.cmake'], capture_output=True, text=True, check=True).stderr  # (message() writes to stderr)
    return [l.strip() for l in listing.splitlines() if l.strip().endswith(('.cpp', '.cppm'))]


LEVEL = '-O1'
OUT = None  # --out DIR: archives go there instead of to the VM
LOW = {}  # source -> flags added for it alone (bisecting a miscompile: -O0, -fvir-passes=-NAME)


def compile_command(vxx, source, out, extra):
    headers = system_includes(R)
    cmd = [vxx, '--target=x86_64-pc-windows-msvc', '-resource-dir=/usr/lib/llvm-23/lib/clang/23', '-x',
           'c++-module' if source.endswith('.cppm') else 'c++',
           '-std=gnu++23', '-fno-exceptions', '-fno-rtti', LEVEL, '-I', 'include', '-I', 'include/host-vcc', '-I',
           'include/host-windows', '-I', f'{R}/build/linux/src/generated/include', '-I', '.',
           '-DVLEX_SCALAR=1', '-DVCC_INCDIR="/x"', '-DNOMINMAX', '-DWIN32_LEAN_AND_MEAN', '-D_CRT_SECURE_NO_WARNINGS',
           '-D_LIBCPP_VERBOSE_ABORT(...)=__builtin_abort()']  # (libc++'s own is in its library, which is not linked)
    for h in headers:
        cmd += ['-isystem', h]
    # (nothing may come before a module unit's `module;`: its own #includes read host/posix.h)
    with open(f'{SRC}/{source}', encoding='utf-8') as text:
        if not re.search(r'^(export )?module\b', text.read(), re.M):
            cmd += ['-include', 'host/posix.h']
    return cmd + extra + ['-c', source, '-o', out]


def compile_all(vxx, sources, directory, jobs, extra=()):
    def one(source):
        out = f'{directory}/{source.replace("/", "_")}.obj'
        flags = list(extra)
        flags += LOW.get(source, [])
        flags += [f'-fprebuilt-module-path={directory}']
        if source.endswith('.cppm'):
            # (DIR/NAME.cppm is the module NAME, another file of DIR its partition: sources.cmake)
            module, unit = os.path.basename(os.path.dirname(source)), os.path.basename(source)[:-5]
            name = unit if unit == module else f'{module}-{unit}'
            flags += [f'-fmodule-output={directory}/{name}.pcm']
        p = subprocess.run(compile_command(vxx, source, out, flags), cwd=SRC, capture_output=True, text=True)
        return source, p.returncode, p.stderr
    failed = 0
    # the interface units, in the list's order, before what imports them
    interfaces = [s for s in sources if s.endswith('.cppm')]
    others = [s for s in sources if not s.endswith('.cppm')]
    with concurrent.futures.ThreadPoolExecutor(jobs) as pool:
        for source, rc, err in [*map(one, interfaces), *pool.map(one, others)]:
            if rc:
                failed += 1
                print(f'compile failed: {source}\n  ' + next((l for l in err.splitlines() if 'error' in l), '')[:200])
    return failed


def vccrt(vxx, directory):
    env = dict(os.environ, CC=f'{vxx} --target=x86_64-pc-windows-msvc -resource-dir=/usr/lib/llvm-23/lib/clang/23',
               VCC_BIN=os.path.dirname(vxx))
    subprocess.run(['sh', f'{SRC}/runtime/build.sh', f'{directory}/vccrt'], env=env, check=True)
    shutil.copy(f'{directory}/vccrt/libvccrt.a', directory)


def in_vm(vm, archive, guest_archive, script):
    if not vm:  # --out: the archive is the product, a Windows runner links it (src/scripts/msvc-link-self.ps1 -Archive)
        shutil.copy(archive, f'{OUT}/{guest_archive}')
        return
    vm_dir = os.path.dirname(vm)
    subprocess.run(['scp', '-q', *SCP, archive, f'Administrator@127.0.0.1:/{guest_archive}'], cwd=vm_dir, check=True)
    r = subprocess.run([vm, 'ssh', f'& Z:\\src\\scripts\\{script}'], cwd=vm_dir)
    if r.returncode:
        sys.exit(r.returncode)


LIBS = ['msvcrt.lib', 'vcruntime.lib', 'ucrt.lib', 'kernel32.lib', 'user32.lib', 'advapi32.lib', 'ws2_32.lib',
        'oldnames.lib', 'shell32.lib', 'ole32.lib', 'dbghelp.lib']


def vlink_all(vlink, sdk, objects, outputs, extra):
    """Link each (objects, exe) of `outputs` with vlink in link.exe mode; returns the failures."""
    failed = 0
    for objs, exe in outputs:
        p = subprocess.run([vlink, '/nologo', f'/OUT:{exe}', '/SUBSYSTEM:CONSOLE', '/OPT:REF', f'/LIBPATH:{sdk}',
                            *objs, *LIBS, *extra], capture_output=True, text=True)
        if p.returncode:
            failed += 1
            print(f'vlink failed: {exe}\n  ' + p.stderr[:300])
    return failed


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--sources', action='store_true')
    p.add_argument('--tests', action='store_true')
    p.add_argument('--vlink', metavar='SDKLIBDIR')
    p.add_argument('-j', type=int, default=6)
    p.add_argument('-O', default='1', choices=['0', '1', '2', '3'], help='the level vcc is built at (default 1)')
    p.add_argument('--low', action='append', default=[], metavar='SOURCE', help='SOURCE or SOURCE=FLAG: compile it at -O0, or with FLAG (bisecting)')
    p.add_argument('--vm', default=os.path.expanduser('~/vm/winmsvc/vm.sh'))
    p.add_argument('--out', metavar='DIR', help='write vccself-objs.tgz and vccut.tgz to DIR instead of linking in the VM (CI: msvc.yml)')
    p.add_argument('--vxx', default=f'{R}/build/linux/src/v++')
    a = p.parse_args()
    global LEVEL, OUT
    if a.out:
        OUT = os.path.abspath(a.out)
        os.makedirs(OUT, exist_ok=True)
        a.vm = None
    LEVEL = '-O' + a.O
    for item in a.low:
        source, _, flag = item.partition('=')
        LOW[source] = [flag or '-O0']
    if not (a.sources or a.tests):
        a.sources = a.tests = True
    os.makedirs(f'{R}/build', exist_ok=True)
    with tempfile.TemporaryDirectory(prefix='msvc-self-', dir=f'{R}/build') as tmp:
        if a.sources:
            objs = f'{tmp}/msvc'
            os.makedirs(objs)
            if compile_all(a.vxx, sources(), objs, a.j):
                sys.exit(1)
            vccrt(a.vxx, objs)
            subprocess.run(['tar', 'czf', f'{tmp}/objs.tgz', '-C', tmp, 'msvc'], check=True)
            in_vm(a.vm, f'{tmp}/objs.tgz', 'vccself-objs.tgz', 'msvc-link-self.ps1')
        if a.tests:
            objs = f'{tmp}/ut'
            os.makedirs(objs)
            tests = [f'test/{d}/{f}' for d in ('common', 'port') for f in sorted(os.listdir(f'{SRC}/test/{d}'))
                     if '-test.' in f]
            library = [n for n in sources() if n.startswith(('common/', 'port/'))]
            if compile_all(a.vxx, library, objs, a.j, ['-I', 'test/common']) or compile_all(
                    a.vxx, tests, objs, a.j, ['-I', 'test/common']):
                sys.exit(1)
            for f in os.listdir(objs):
                if f.startswith(tuple(n.replace('/', '_') for n in library)):
                    os.rename(f'{objs}/{f}', f'{objs}/lib_{f}')
            vccrt(a.vxx, objs)
            subprocess.run(['tar', 'czf', f'{tmp}/ut.tgz', '-C', objs, '.'], check=True)
            if a.vlink:
                vlink = os.path.join(os.path.dirname(a.vxx), 'vlink')
                exes = f'{tmp}/exes'
                os.makedirs(exes)
                lib = sorted(f'{objs}/{f}' for f in os.listdir(objs) if f.startswith('lib_'))
                jobs = [([f'{objs}/{f}', *lib], f'{exes}/{f.split(".")[0]}.exe') for f in sorted(os.listdir(objs))
                        if '-test.' in f]
                if vlink_all(vlink, os.path.abspath(a.vlink), objs, jobs, [f'{objs}/libvccrt.a']):
                    sys.exit(1)
                subprocess.run(['tar', 'czf', f'{tmp}/exes.tgz', '-C', exes, '.'], check=True)
                in_vm(a.vm, f'{tmp}/exes.tgz', 'vccexes.tgz', 'msvc-run-exes.ps1')
            else:
                in_vm(a.vm, f'{tmp}/ut.tgz', 'vccut.tgz', 'msvc-unit-tests.ps1')


main()

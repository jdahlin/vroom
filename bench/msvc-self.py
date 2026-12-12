#!/usr/bin/env python3
"""msvc-self.py: vcc compiled by vcc for x86_64-pc-windows-msvc, linked by MSVC's link.exe, tested on Windows.

  bench/msvc-self.py [--sources] [--tests] [-j N] [--vm PATH/vm.sh]

Needs the Windows VM (vm.sh ssh reaches an administrator session with MSVC Build Tools), the MSVC and UCRT
headers exported to build/msvc-win/ (bench/msvc-export-headers.sh) and libc++'s to build/msvc-libcxx/v1.
Everything is compiled here, on Linux, by vpp --target=x86_64-pc-windows-msvc; only linking and running
happen in the VM.

  --sources  all of src/msvc-vpp-sources.txt, linked into vpp-self.exe (bench/msvc-link-self.ps1)
  --tests    the unit tests of src/test/common and src/test/port, each linked and run (bench/msvc-unit-tests.ps1)
"""
import argparse
import concurrent.futures
import os
import shutil
import subprocess
import sys
import tempfile

R = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SRC = f'{R}/src'
SCP = ['-P', '2222', '-o', 'UserKnownHostsFile=run/known_hosts', '-o', 'LogLevel=ERROR']
LIBRARY = ['common/fail.cpp', 'common/constant-arithmetic.cpp', 'port/reserve.cpp', 'port/task.cpp',
           'port/windows/directory.cpp']


LEVEL = '-O0'
LOW = {}  # source -> flags added for it alone (bisecting a miscompile: -O0, -fvir-passes=-NAME)


def compile_command(vpp, source, out, extra):
    headers = [f'{R}/build/msvc-libcxx/v1', '/usr/lib/llvm-23/lib/clang/23/include'] + [
        f'{R}/build/msvc-win/{i}' for i in range(5)]
    cmd = [vpp, '--target=x86_64-pc-windows-msvc', '-resource-dir=/usr/lib/llvm-23/lib/clang/23', '-x', 'c++',
           '-std=gnu++23', '-fno-exceptions', '-fno-rtti', LEVEL, '-I', 'include', '-I', 'include/host-vcc', '-I',
           'include/host-windows', '-include', 'host/posix.h', '-I', f'{R}/build/linux/src/generated/include', '-I', '.',
           '-DVLEX_SCALAR=1', '-DVCC_INCDIR="/x"', '-DNOMINMAX', '-DWIN32_LEAN_AND_MEAN', '-D_CRT_SECURE_NO_WARNINGS']
    for h in headers:
        cmd += ['-isystem', h]
    return cmd + extra + ['-c', source, '-o', out]


def compile_all(vpp, sources, directory, jobs, extra=()):
    def one(source):
        out = f'{directory}/{source.replace("/", "_")}.obj'
        flags = list(extra)
        flags += LOW.get(source, [])
        p = subprocess.run(compile_command(vpp, source, out, flags), cwd=SRC, capture_output=True, text=True)
        return source, p.returncode, p.stderr
    failed = 0
    with concurrent.futures.ThreadPoolExecutor(jobs) as pool:
        for source, rc, err in pool.map(one, sources):
            if rc:
                failed += 1
                print(f'compile failed: {source}\n  ' + next((l for l in err.splitlines() if 'error' in l), '')[:200])
    return failed


def vccrt(vpp, directory):
    env = dict(os.environ, CC=f'{vpp} --target=x86_64-pc-windows-msvc -resource-dir=/usr/lib/llvm-23/lib/clang/23',
               VCC_BIN=os.path.dirname(vpp))
    subprocess.run(['sh', f'{SRC}/runtime/build.sh', f'{directory}/vccrt'], env=env, check=True)
    shutil.copy(f'{directory}/vccrt/libvccrt.a', directory)


def in_vm(vm, archive, guest_archive, script):
    vm_dir = os.path.dirname(vm)
    subprocess.run(['scp', '-q', *SCP, archive, f'Administrator@127.0.0.1:/{guest_archive}'], cwd=vm_dir, check=True)
    subprocess.run([vm, 'ssh', f'& Z:\\bench\\{script}'], cwd=vm_dir)


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--sources', action='store_true')
    p.add_argument('--tests', action='store_true')
    p.add_argument('-j', type=int, default=6)
    p.add_argument('-O', default='0', choices=['0', '1', '2', '3'], help='the level vcc is built at (default 0: -O1 miscompiles, doc/PLAN-msvc.md)')
    p.add_argument('--low', action='append', default=[], metavar='SOURCE', help='SOURCE or SOURCE=FLAG: compile it at -O0, or with FLAG (bisecting)')
    p.add_argument('--vm', default=os.path.expanduser('~/vm/winmsvc/vm.sh'))
    p.add_argument('--vpp', default=f'{R}/build/linux/src/vpp')
    a = p.parse_args()
    global LEVEL
    LEVEL = '-O' + a.O
    for item in a.low:
        source, _, flag = item.partition('=')
        LOW[source] = [flag or '-O0']
    if not (a.sources or a.tests):
        a.sources = a.tests = True
    with tempfile.TemporaryDirectory(prefix='msvc-self-', dir=f'{R}/build') as tmp:
        if a.sources:
            objs = f'{tmp}/msvc'
            os.makedirs(objs)
            names = [l.strip() for l in open(f'{SRC}/msvc-vpp-sources.txt') if l.strip().endswith('.cpp')]
            if compile_all(a.vpp, names, objs, a.j):
                sys.exit(1)
            vccrt(a.vpp, objs)
            subprocess.run(['tar', 'czf', f'{tmp}/objs.tgz', '-C', tmp, 'msvc'], check=True)
            in_vm(a.vm, f'{tmp}/objs.tgz', 'vccself-objs.tgz', 'msvc-link-self.ps1')
        if a.tests:
            objs = f'{tmp}/ut'
            os.makedirs(objs)
            tests = [f'test/{d}/{f}' for d in ('common', 'port') for f in sorted(os.listdir(f'{SRC}/test/{d}'))
                     if '-test.' in f]
            if compile_all(a.vpp, LIBRARY, objs, a.j, ['-I', 'test/common']) or compile_all(
                    a.vpp, tests, objs, a.j, ['-I', 'test/common']):
                sys.exit(1)
            for f in os.listdir(objs):
                if f.startswith(tuple(n.replace('/', '_') for n in LIBRARY)):
                    os.rename(f'{objs}/{f}', f'{objs}/lib_{f}')
            vccrt(a.vpp, objs)
            subprocess.run(['tar', 'czf', f'{tmp}/ut.tgz', '-C', objs, '.'], check=True)
            in_vm(a.vm, f'{tmp}/ut.tgz', 'vccut.tgz', 'msvc-unit-tests.ps1')


main()

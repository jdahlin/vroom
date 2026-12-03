#!/usr/bin/env python3
"""bench/v8/vcc-cc.py: clang/clang++ for V8's own GN build, so that ninja
builds d8 with vcc (bench/v8/vcc-toolchain.sh makes the toolchain directory
whose bin/clang and bin/clang++ run this).

A C or C++ compile (-c of a .c/.cc/.cpp) goes to vpp with clang's command
line; when vpp refuses the TU, clang compiles it and the TU is appended to
$VCC_CC_LOG (default: refused.log next to this toolchain).  A link of an
executable gets --ld-path=vlink.  Anything else (.S, probes, -E) is clang's.
VCC_CC_CLANG=1 makes every compile clang's (a reference build).
"""
import os
import sys

HERE = os.path.dirname(os.path.realpath(__file__))
TOOLCHAIN = os.path.dirname(os.path.dirname(os.path.abspath(sys.argv[0])))
REAL = os.environ.get('VCC_CC_REAL', os.path.join(TOOLCHAIN, 'real', 'bin'))
BIN = os.environ.get('VCC_BIN', os.path.join(HERE, '..', '..', 'build',
                                             'linux', 'src'))
SOURCES = ('.c', '.cc', '.cpp', '.cxx')


def real(name, args):
    path = os.path.join(REAL, name)
    os.execv(path, [path] + args)


def main():
    name = os.path.basename(sys.argv[0])
    args = sys.argv[1:]
    compile_only = '-c' in args
    source = [a for a in args if a.endswith(SOURCES) and not a.startswith('-')]
    if not compile_only:
        # (shared objects: rustc's proc macros, run by the build only, need
        # --version-script, which vlink does not take yet: clang's linker)
        if '-o' in args and '-E' not in args and '-fsyntax-only' not in args \
                and '-shared' not in args and not source:
            args = args + ['--ld-path=' + os.path.join(BIN, 'vlink')]
        real(name, args)
    if not source or os.environ.get('VCC_CC_CLANG'):
        real(name, args)
    pid = os.fork()
    if pid == 0:
        vpp = os.path.join(BIN, 'vpp')
        if name.endswith('++'):
            os.execv(vpp, [vpp, '-x', 'c++'] + args)
        os.execv(vpp, [vpp] + args)
    _, status = os.waitpid(pid, 0)
    if os.waitstatus_to_exitcode(status) == 0:
        return 0
    log = os.environ.get('VCC_CC_LOG', os.path.join(TOOLCHAIN, 'refused.log'))
    with open(log, 'a') as f:
        f.write('%s %s\n' % (os.getcwd(), source[0]))
    real(name, args)


if __name__ == '__main__':
    sys.exit(main())

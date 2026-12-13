#!/usr/bin/env python3
"""Build vcc's tools with CMake and Ninja (src/CMakeLists.txt): what scripts
and CI call to build vcc.

    bench/vccbuild.py [-j N] [-k] [--out DIR] [--no-unity] [-D VAR=VALUE]... TARGET...

TARGET is a target of src/CMakeLists.txt (vcc, vref, vbuild, vccrt,
cplusplus-check, fuzz-regress, compile-commands, ...) or one of the
variants, which pick their own OUT:

    vcc-asan   vcc with -DVCC_SANITIZE=address into OUT-asan
    vcc-tsan   vcc with -DVCC_SANITIZE=thread into OUT-tsan

OUT (--out, default bench/hostenv.py's BUILD: build/linux/src, build/src
on macOS) is where the tools go; CMake's tree for it is OUT's sibling
cmake/NAME (build/linux/cmake/src).  `compile-commands` with --no-unity
uses a tree of its own (cmake/NAME-parts-cc) that writes only
OUT/compile_commands.json, so the build in OUT stays a unity build.

Everything is a cache option on the command line; the build reads nothing
from the environment.  build() is the same for Python callers."""

import argparse
import os
import subprocess
import sys

R = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SRC = os.path.join(R, 'src')
VARIANTS = {'vcc-asan': ('address', '-asan'), 'vcc-tsan': ('thread', '-tsan')}


def default_out():
    sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
    from hostenv import BUILD
    return BUILD


def tree(out, suffix=''):
    out = os.path.abspath(out)
    return os.path.join(os.path.dirname(out), 'cmake', os.path.basename(out) + suffix)


def build(targets, out=None, jobs=None, keep_going=False, unity=True, defs=(), src=SRC,
          stdout=None, stderr=None):
    """Configure (each time: cheap) and build TARGETS; the return code of the
    first step that fails, else 0."""
    out = os.path.abspath(out or default_out())
    groups = {}	# (OUT, sanitizer, unity, tree suffix) -> targets
    for t in targets:
        if t in VARIANTS:
            san, sfx = VARIANTS[t]
            groups.setdefault((out + sfx, san, unity, ''), []).append('vcc')
        elif t == 'compile-commands' and not unity:
            groups.setdefault((out, '', False, '-parts-cc'), []).append(t)
        else:
            groups.setdefault((out, '', unity, ''), []).append(t)
    for (o, san, uni, sfx), ts in groups.items():
        bdir = tree(o, sfx)
        cfg = ['cmake', '-S', src, '-B', bdir, '-G', 'Ninja', '--log-level=WARNING',
               '-DCMAKE_C_COMPILER=clang', '-DCMAKE_CXX_COMPILER=clang++', '-DCMAKE_ASM_COMPILER=clang',
               f'-DVCC_OUT={o}', f'-DVCC_SANITIZE={san}', f'-DVCC_UNITY={"ON" if uni else "OFF"}']
        cfg += [f'-D{d}' for d in defs]
        rc = subprocess.run(cfg, stdout=stdout, stderr=stderr).returncode
        if rc:
            return rc
        cmd = ['cmake', '--build', bdir, '--target', *ts]
        if jobs:
            cmd += ['-j', str(jobs)]
        if keep_going:
            cmd += ['--', '-k', '0']
        rc = subprocess.run(cmd, stdout=stdout, stderr=stderr).returncode
        if rc:
            return rc
    return 0


def main():
    if sys.argv[1:2] == ['test']:	# `vccbuild.py test [ctest options]`: build the tools, run ctest (src/tests.cmake)
        rc = build(['vcc'], None, os.cpu_count())
        if rc:
            sys.exit(rc)
        sys.exit(subprocess.run(['ctest', '--output-on-failure', *sys.argv[2:]], cwd=tree(os.path.abspath(default_out()))).returncode)
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('targets', nargs='+', metavar='TARGET')
    ap.add_argument('-j', '--jobs', type=int)
    ap.add_argument('-k', '--keep-going', action='store_true')
    ap.add_argument('--out', help='where the tools go (default: hostenv.BUILD)')
    ap.add_argument('--no-unity', dest='unity', action='store_false', help='-DVCC_UNITY=OFF: file by file')
    ap.add_argument('-D', dest='defs', action='append', default=[], metavar='VAR=VALUE', help='a cache option')
    a = ap.parse_args()
    sys.exit(build(a.targets, a.out, a.jobs, a.keep_going, a.unity, a.defs))


if __name__ == '__main__':
    main()

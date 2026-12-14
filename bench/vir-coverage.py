#!/usr/bin/env python3
"""
Line coverage of the VIR builder (src/codegen/vir/) over the C suites
(doc/PLAN-vir-passes.md V0): a build with --coverage compiles every suite TU
at -O1, -O2 and -O3 for arm64 and x86-64 (`vtest suite vir-dump`) and the shape
tests (`vtest suite vir-shape`); llvm-cov gcov reads the counts.

  bench/vir-coverage.py [-j N] [--no-build] [--lines FILE]

Prints per file lines run / lines; --lines FILE (e.g. unroll.cpp) also
prints that file's lines no input reached: before a pass is ported, each
gets a test or goes.  The build is build/linux/src-cov (~5 min the first
time); the run ~10 min.
"""
import argparse, glob, os, re, shutil, subprocess, sys, tempfile
LLVM_BIN = os.environ.get('LLVM', '/usr') + '/bin'

R = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BIN = f'{R}/build/linux/src-cov'
TREE = f'{R}/build/linux/cmake/src-cov'


def run(cmd):
    subprocess.run(cmd, check=True, cwd=R)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('-j', type=int, default=6)
    ap.add_argument('--no-build', action='store_true', help='use the counts there are')
    ap.add_argument('--lines')
    a = ap.parse_args()
    if not a.no_build:
        cfg = ['cmake', '--preset', 'vcc', '-B', TREE, f'-DVCC_OUT={BIN}', '-DCMAKE_CXX_FLAGS=--coverage',
               '-DCMAKE_C_FLAGS=--coverage', '-DCMAKE_EXE_LINKER_FLAGS=--coverage']
        if subprocess.run(cfg, cwd=f'{R}/src').returncode or \
                subprocess.run(['cmake', '--build', TREE, '--target', 'vcc', '-j', str(a.j)]).returncode:
            sys.exit('vir-coverage: build failed')
        for f in glob.glob(f'{TREE}/**/*.gcda', recursive=True):
            os.unlink(f)
        for t in ('aarch64-linux-gnu', 'x86_64-linux-gnu'):
            for o in '123':
                run([f'{BIN}/vtest', 'suite', {'aarch64-linux-gnu': 'vir-dump', 'x86_64-linux-gnu': 'vir-dump-x86'}[t],
                     '-j', str(a.j), '-O', o])
        run([f'{BIN}/vtest', 'suite', 'vir-shape', '-j', str(a.j)])
    unity = f'{TREE}/CMakeFiles/mod_codegen.dir/unity'
    work = tempfile.mkdtemp()
    subprocess.run([LLVM_BIN + '/llvm-cov', 'gcov', '-o', unity, f'{unity}/codegen.cpp.gcda'],
                   cwd=work, capture_output=True, check=True)
    total_hit = total = 0
    for f in sorted(glob.glob(f'{work}/*.gcov')):
        src, rows, missed = None, 0, []
        hit = 0
        for line in open(f, errors='replace'):
            m = re.match(r'\s*([^:]+):\s*(\d+):(.*)', line)
            if not m:
                continue
            count, n, text = m[1].strip(), int(m[2]), m[3]
            if n == 0 and text.startswith('Source:'):
                src = text[7:]
            if count == '-':
                continue
            rows += 1
            if count in ('#####', '====='):
                missed.append((n, text))
            else:
                hit += 1
        if not src or '/codegen/vir/' not in src:
            continue
        total_hit += hit
        total += rows
        name = os.path.basename(src)
        print(f'{name:32} {hit:5}/{rows:5} {100 * hit / max(rows, 1):5.1f}%')
        if a.lines == name:
            for n, text in missed:
                print(f'    {n:5}: {text}')
    print(f'{"all":32} {total_hit:5}/{total:5} {100 * total_hit / max(total, 1):5.1f}%')
    shutil.rmtree(work)


if __name__ == '__main__':
    main()

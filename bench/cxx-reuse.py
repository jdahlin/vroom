#!/usr/bin/env python3
"""C++ TUs compiled in one process, as vccd does, against a process of their own.

  bench/cxx-reuse.py [-j N] [-O LEVEL] [PAT]

A process keeps the tables of one translation unit for the next (the job
region pools, port/job-regions.h, which stable-array.h and the C front end
share), so a program that reads what an earlier one left behind compiles
differently there.  Every src/test/cxx/run program vpp compiles is compiled
alone, then all of them in one vpp --batch with VCC_VMREG_CHECK=1: a region
handed back as scratch is filled with 0xa5 and a wrong count of used bytes is
an internal error.  The objects must be byte for byte the same.
"""
import importlib.util, os, re, shlex, subprocess, sys, tempfile
from multiprocessing.pool import ThreadPool

B = os.path.dirname(os.path.abspath(__file__))
spec = importlib.util.spec_from_file_location('cr', f'{B}/cxx-run.py')
cr = importlib.util.module_from_spec(spec)
spec.loader.exec_module(cr)


def job(name, level):
    """(name, vpp's arguments but for the output)"""
    src = f'{cr.TESTS}/{name}.cpp'
    with open(src, errors='replace') as f:
        found = re.search(r'cxx-run-flags:(.*?)\*/', f.read(2000))
    flags = shlex.split(found.group(1)) if found else []
    return name, cr.CXX + flags + [f'-O{level}', '-c', src]


def read(path):
    try:
        with open(path, 'rb') as f:
            return f.read()
    except OSError:
        return None


def main(argv):
    jobs_n, level, pattern = 6, '2', ''
    while argv:
        a = argv.pop(0)
        if a == '-j':
            jobs_n = int(argv.pop(0))
        elif a == '-O':
            level = argv.pop(0)
        else:
            pattern = a
    names = sorted(f[:-4] for f in os.listdir(cr.TESTS)
                   if f.endswith('.cpp') and pattern in f)
    with tempfile.TemporaryDirectory(prefix='cxx-reuse-') as wd:
        def alone(j):
            name, args = j
            p = subprocess.run([cr.VPP] + args + ['-o', f'{wd}/{name}.alone.o'],
                               capture_output=True, timeout=600)
            return p.returncode == 0

        jobs = [job(n, level) for n in names]
        compiled = ThreadPool(jobs_n).map(alone, jobs)
        jobs = [j for j, ok in zip(jobs, compiled) if ok]
        if not jobs:
            print('cxx-reuse: nothing compiled')
            return 1
        listed = f'{wd}/jobs'
        with open(listed, 'w') as f:
            for name, args in jobs:
                f.write('\x1f'.join(['-'] + args + ['-o', f'{wd}/{name}.batch.o']) + '\n')
        p = subprocess.run([cr.VPP, '--batch', listed, '-j', str(jobs_n)],
                           capture_output=True, timeout=1800,
                           env=dict(os.environ, VCC_VMREG_CHECK='1'))
        differ = [n for n, _ in jobs
                  if read(f'{wd}/{n}.batch.o') != read(f'{wd}/{n}.alone.o')]
        for n in differ[:20]:
            print(f'FAIL {n}: the object differs in a process shared with other programs')
        if p.returncode:
            print(p.stderr.decode(errors='replace')[-2000:])
        print(f'cxx-reuse: {len(jobs) - len(differ)} identical, {len(differ)} differ '
              f'({len(jobs)} programs, -O{level})')
        return 1 if differ or p.returncode else 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))

#!/usr/bin/env python3
"""How much of its function each variable has a location for, at -g -O2
(doc/PLAN-debuginfo.md D5e): a measurement against clang, not a test (the unit tests of
src/test/debug-coverage are `vtest suite debug-coverage`).

    bench/debug-coverage.py [-j N]        llvm-dwarfdump --statistics over the C
                                          suites' objects, vcc's against clang's
"""
import argparse, concurrent.futures, glob, importlib.util, json, os, re, subprocess, sys, tempfile

B = os.path.dirname(os.path.abspath(__file__))
spec = importlib.util.spec_from_file_location('ct', f'{B}/ctests_lib.py')
ct = importlib.util.module_from_spec(spec)
spec.loader.exec_module(ct)


def dwarfdump(*args):
    return subprocess.run([ct.llvm('llvm-dwarfdump'), *args], capture_output=True, text=True, check=True).stdout


def statistics(source):
    """(vcc's, clang's) statistics of one program, or None when either does not build"""
    both = []
    with tempfile.TemporaryDirectory() as tmp:
        for compiler in (ct.VPP, ct.llvm('clang')):
            try:
                subprocess.run([compiler, '-g', '-O2', '-w', '-c', source, '-o', f'{tmp}/a.o'],
                               check=True, capture_output=True, timeout=60)
            except (subprocess.CalledProcessError, subprocess.TimeoutExpired):
                return None
            both.append(json.loads(dwarfdump('--statistics', f'{tmp}/a.o')))
    return both


# (name, part, whole, whether the part is what is not located)
METRICS = [('variables with any location', '#variables with 0% of parent scope covered by DW_AT_location',
            '#variables processed by location statistics', True)]
METRICS += [(f'{kind} bytes located', f'sum_all_{key}(#bytes in parent scope covered by DW_AT_location)',
             f'sum_all_{key}(#bytes in parent scope)', False)
            for kind, key in (('parameter', 'params'), ('local', 'local_vars'))]


def suites(jobs):
    tests = os.path.join(B, '..', 'src', 'test')
    for suite in ('vcc', 'gcc-torture/execute', 'tcc-tests2'):
        sources = sorted(glob.glob(f'{tests}/{suite}/*.c'))
        files = []
        with concurrent.futures.ThreadPoolExecutor(jobs) as pool:
            files = [both for both in pool.map(statistics, sources) if both]
        if not files:
            sys.exit(f'{suite}: nothing measured')
        print(f'{suite}: {len(files)} of {len(sources)} files, mean over files    vcc   clang')
        for what, part, whole, invert in METRICS:
            means = []
            for side in (0, 1):
                ratios = [f[side].get(part, 0) / f[side][whole] for f in files if f[side].get(whole)]
                if not ratios:
                    means.append('   n/a ')
                    continue
                mean = sum(ratios) / len(ratios)
                if invert:
                    mean = 1 - mean
                means.append(f'{100 * mean:6.1f}%')
            print(f'  {what:36} {means[0]} {means[1]}')


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument('-j', type=int, default=6)
    ap.add_argument('--bin-dir')
    a = ap.parse_args()
    if a.bin_dir:
        ct.VPP = os.path.abspath(os.path.join(a.bin_dir, 'vpp'))
    suites(a.j)
    return 0


sys.exit(main())

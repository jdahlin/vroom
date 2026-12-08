#!/usr/bin/env python3
"""How much of its function each variable has a location for, at -g -O2
(doc/PLAN-debuginfo.md D5e).  No debugger: llvm-dwarfdump reads the objects.

    bench/debug-coverage.py [-v]          the unit tests, src/test/debug-coverage
    bench/debug-coverage.py suites [-j N] llvm-dwarfdump --statistics over the C
                                          suites' objects, vcc's against clang's

A test says in "// COVER target: name=percent ..." lines the least part of the
(one) function f's bytes each variable is located for; a variable with less, or
missing, fails (name=missing: a known gap, which
fails once it is described).  -v prints vcc's and clang's figures.  Raise a floor when vcc
gets better.
"""
import argparse, concurrent.futures, glob, importlib.util, json, os, re, subprocess, sys, tempfile

B = os.path.dirname(os.path.abspath(__file__))
spec = importlib.util.spec_from_file_location('ct', f'{B}/vcc-ctests.py')
ct = importlib.util.module_from_spec(spec)
spec.loader.exec_module(ct)
TESTS = os.path.join(B, '..', 'src', 'test', 'debug-coverage')
TARGETS = {'x86_64': 'x86_64-linux-gnu', 'aarch64': 'aarch64-linux-gnu'}


def dwarfdump(*args):
    return subprocess.run([ct.llvm('llvm-dwarfdump'), *args], capture_output=True, text=True, check=True).stdout


def coverage(obj):
    """{variable: percent of f's bytes it is located for}"""
    size = None
    found, name, spans, whole = {}, None, 0, False
    for die in re.split(r'\n(?=0x[0-9a-f]+:)', dwarfdump('--debug-info', obj)):
        tag = re.match(r'0x[0-9a-f]+:\s+(DW_TAG_\w+)', die)
        if not tag:
            continue
        if tag[1] == 'DW_TAG_subprogram' and re.search(r'DW_AT_name\s+\("f"\)', die):
            low = int(re.search(r'DW_AT_low_pc\s+\((0x[0-9a-f]+)', die)[1], 16)
            high = int(re.search(r'DW_AT_high_pc\s+\((0x[0-9a-f]+)', die)[1], 16)
            size = high - low
        elif tag[1] in ('DW_TAG_variable', 'DW_TAG_formal_parameter') and size:
            if not (name := re.search(r'DW_AT_name\s+\("(\w+)"\)', die)):
                continue
            ranges = re.findall(r'\[(0x[0-9a-f]+), (0x[0-9a-f]+)\)', die)
            covered = sum(int(h, 16) - int(l, 16) for l, h in ranges)
            if not ranges and re.search(r'DW_AT_(location|const_value)', die):
                covered = size
            found[name[1]] = 100 * covered // size
    return found


def build(compiler, target, source, obj):
    subprocess.run([compiler, f'--target={target}', '-g', '-O2', '-w', '-c', source, '-o', obj], check=True)


def unit_tests(verbose):
    count = failed = 0
    with tempfile.TemporaryDirectory() as tmp:
        for source in sorted(glob.glob(f'{TESTS}/*.c')):
            name = os.path.basename(source)
            with open(source) as f:
                floors = re.findall(r'^// COVER (\w+): (.+)$', f.read(), re.M)
            if not floors:
                sys.exit(f'{name}: no COVER line')
            for arch, wanted in floors:
                build(ct.VPP, TARGETS[arch], source, f'{tmp}/vcc.o')
                got = coverage(f'{tmp}/vcc.o')
                if verbose:
                    build(ct.llvm('clang'), TARGETS[arch], source, f'{tmp}/clang.o')
                    print(f'{name} {arch}: vcc {got} clang {coverage(f"{tmp}/clang.o")}')
                for item in wanted.split():
                    variable, floor = item.split('=')
                    count += 1
                    if floor == 'missing':  # (a known gap)
                        if variable in got:
                            print(f'FAIL {name} {arch}: {variable}: now described ({got[variable]}): give it a floor')
                            failed += 1
                    elif got.get(variable, -1) < int(floor):
                        print(f'FAIL {name} {arch}: {variable}: {got.get(variable, "missing")}, at least {floor}')
                        failed += 1
    print(f'debug-coverage: {count} variables, {failed} failures')
    return 1 if failed or not count else 0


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
    ap.add_argument('mode', nargs='?', choices=['suites'])
    ap.add_argument('-j', type=int, default=6)
    ap.add_argument('-v', action='store_true')
    ap.add_argument('--bin-dir')
    a = ap.parse_args()
    if a.bin_dir:
        ct.VPP = os.path.abspath(os.path.join(a.bin_dir, 'vpp'))
    if a.mode:
        suites(a.j)
        return 0
    return unit_tests(a.v)


sys.exit(main())

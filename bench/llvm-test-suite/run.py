#!/usr/bin/env python3
"""Generated-code speed: LLVM's test-suite built by vcc, against a stored clang run.

  bench/llvm-test-suite/run.py [-O 0|1|2] build clang|vcc [-j N]
  bench/llvm-test-suite/run.py [-O L] run clang|vcc [-j N] [--repeat N] [--save]
  bench/llvm-test-suite/run.py [-O L] compare [--against FILE] [-v]
  bench/llvm-test-suite/run.py [-O L] all [-j N]   # build vcc, run vcc, compare

-O picks the level of both compilers (default 2); each level has its own
trees and its own clang reference.  The first goal is clang's speed at -O0,
then at -O1, before -O2.

The programs are llvm-test-suite's SingleSource/Benchmarks (144 single-file
C and C++ programs) with the suite's small `test` inputs: each builds
in about a second and runs in milliseconds, programs that run over 2 s
under clang (16 of 129; --max-seconds) are left out, so a run is about 10 s.
By default only the ten programs of QUICK run (a second or two); --all runs
the rest; the reference has all 129.  The source is work/testsuites/llvm-test-suite
(bench/fetch-testsuites.sh llvm-test-suite).

Both builds use the suite's own CMake configuration with clang as the
compiler; for vcc a compiler launcher (vcc-launcher) puts vpp in place of
clang for every compile, and clang links, so the only difference is the
generated code.  C++ uses libc++ in both.  lit runs each program and checks
its output against the suite's reference (fpcmp tolerances included): a
program vcc miscompiles fails and is not compared.  A program vcc cannot
compile has no executable and is listed as such.

Each RUN line runs under perf stat (perfrun) for instructions:u, cycles:u
and task-clock; instructions is the main metric, since it barely moves on a
loaded machine.  clang's numbers are measured once, on a quiet machine
(`run clang --repeat 5 -j 1 --save`, the minimum of each counter), and kept
in bench/llvm-test-suite/clang-OL.json, one per level; vcc's runs are compared against it.

Trees: build/llvm-test-suite/NAME-OL (git-ignored).  VPP picks the vcc binary
(default: this checkout's build); CLANG/CLANGXX the reference compilers.
"""
import argparse, json, math, os, platform, re, shutil, subprocess, sys, time

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
sys.path.insert(0, os.path.dirname(HERE))
from work_dir import work_dir
LINUX = sys.platform == 'linux'
BUILD = os.environ.get('VCC_BUILD') or os.path.join(os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))), 'build', 'linux/src' if LINUX else 'src')
WORK = work_dir()
LLVM_BIN = os.environ.get('LLVM', '/usr') + '/bin'

SUITE = os.path.join(WORK, 'testsuites', 'llvm-test-suite')
OUT = os.path.join(ROOT, 'build', 'llvm-test-suite')
LEVEL = 2
CLANG = os.environ.get('CLANG') or LLVM_BIN + '/clang'
CLANGXX = os.environ.get('CLANGXX') or LLVM_BIN + '/clang++'
LIT = os.environ.get('LIT') or LLVM_BIN + '/lit'
VPP = os.environ.get('VPP') or os.path.join(BUILD, 'vpp')
SUBDIRS = 'SingleSource/Benchmarks'
# the default set: ten quick programs (20-320 ms under clang), integer,
# pointer-chasing, floating point, loops and C++ abstraction
QUICK = [f'SingleSource/Benchmarks/{n}' for n in (
    'Dhrystone/dry', 'Stanford/Puzzle', 'Stanford/Treesort', 'McGill/chomp',
    'Misc/richards_benchmark', 'Misc/mandel', 'BenchmarkGame/n-body',
    'BenchmarkGame/spectral-norm', 'Polybench/linear-algebra/kernels/mvt/mvt',
    'Adobe-C++/loop_unroll')]


def tree(name):
    return os.path.join(OUT, f'{name}-O{LEVEL}')


def reference():
    return os.path.join(HERE, f'clang-O{LEVEL}.json')


def build(name, jobs):
    if not os.path.isdir(SUITE):
        sys.exit(f'no {SUITE}: bench/fetch-testsuites.sh llvm-test-suite')
    d = tree(name)
    os.makedirs(d, exist_ok=True)
    args = ['cmake', '-G', 'Ninja', '-S', SUITE, '-B', d, '-DCMAKE_BUILD_TYPE=Release',
            f'-DCMAKE_C_FLAGS_RELEASE=-O{LEVEL}', f'-DCMAKE_CXX_FLAGS_RELEASE=-O{LEVEL}',
            f'-DCMAKE_C_COMPILER={CLANG}', f'-DCMAKE_CXX_COMPILER={CLANGXX}',
            '-DCMAKE_CXX_FLAGS=-stdlib=libc++', '-DCMAKE_EXE_LINKER_FLAGS=-stdlib=libc++',
            f'-DTEST_SUITE_SUBDIRS={SUBDIRS}', '-DTEST_SUITE_RUN_TYPE=test',
            '-DTEST_SUITE_BENCHMARKING_ONLY=ON', '-DTEST_SUITE_COLLECT_COMPILE_TIME=OFF',
            f'-DTEST_SUITE_LIT={LIT}', f'-DTEST_SUITE_RUN_UNDER={os.path.join(HERE, "perfrun")}']
    if name == 'vcc':
        launcher = os.path.join(HERE, 'vcc-launcher')
        args += [f'-DCMAKE_C_COMPILER_LAUNCHER={launcher}', f'-DCMAKE_CXX_COMPILER_LAUNCHER={launcher}']
    env = dict(os.environ, VPP=VPP)
    subprocess.run(args, check=True, stdout=subprocess.DEVNULL, env=env)
    # SingleSource/CMakeLists.txt copies it, which a subdirectory alone skips
    shutil.copy(os.path.join(SUITE, 'SingleSource/lit.local.cfg'), os.path.join(d, 'SingleSource'))
    if name == 'vcc':  # the commands name clang: a new vpp changes none of them
        subprocess.run(['ninja', '-C', d, '-t', 'clean'], stdout=subprocess.DEVNULL, check=True)
    t = time.time()
    p = subprocess.run(['ninja', '-C', d, '-k', '0', f'-j{jobs}'], env=env,
                       stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
    with open(os.path.join(d, 'build.log'), 'w') as f:
        f.write(p.stdout)
    failed = [l.split('FAILED: ', 1)[1] for l in p.stdout.splitlines() if l.startswith('FAILED: ')]
    print(f'{name}: built in {time.time() - t:.1f} s, {len(failed)} failed steps (log {d}/build.log)')


def parse_perf(path):
    """counter sums over the RUN lines of one repetition, one dict per repetition"""
    reps, cur = [], None
    with open(path) as f:
        for line in f:
            if line.startswith('# started on'):
                cur = {}
                reps.append(cur)
                continue
            parts = line.strip().split(',')
            if len(parts) < 3 or cur is None:
                continue
            event = parts[2].split(':')[0]
            try:
                v = float(parts[0])
            except ValueError:
                continue
            cur[event] = cur.get(event, 0) + v
    return reps


def slow_programs(max_seconds):
    """the reference's programs that ran longer than max_seconds under clang"""
    if not max_seconds or not os.path.exists(reference()):
        return []
    with open(reference()) as f:
        ref = json.load(f)['tests']
    return sorted(n for n, r in ref.items() if r.get('task_clock', 0) > max_seconds * 1000)


def run(name, jobs, repeat, max_seconds, quick):
    d = tree(name)
    lit_filter = []
    slow = slow_programs(max_seconds)
    if quick:
        paths = [os.path.join(d, n + '.test') for n in QUICK]
    else:
        paths = [d]
    if slow and not quick:
        lit_filter = ['--filter-out', '|'.join(re.escape(n.rsplit('/', 1)[1]) + r'\.test$' for n in slow)]
        print(f'{name}: leaving out {len(slow)} programs that run over {max_seconds} s (--max-seconds 0: all)')
    for dirpath, _, files in os.walk(d):
        for f in files:
            if f.endswith('.perf'):
                os.remove(os.path.join(dirpath, f))
    results = {}
    for i in range(repeat):
        out = os.path.join(d, 'lit.json')
        subprocess.run([LIT, '-q', f'-j{jobs}', *lit_filter, '-o', out, *paths], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        with open(out) as f:
            for t in json.load(f)['tests']:
                n = t['name'].split(' :: ', 1)[1].removesuffix('.test')
                r = results.setdefault(n, {'status': t['code']})
                if t['code'] != 'PASS':
                    r['status'] = t['code']
                m = t.get('metrics', {})
                if 'size..text' in m:
                    r['text'] = m['size..text']
    for n, r in results.items():
        if r['status'] != 'PASS':
            continue
        exe = os.path.join(d, n)
        if not os.path.exists(exe + '.perf'):
            r['status'] = 'NOPERF'
            continue
        reps = parse_perf(exe + '.perf')
        # a rep is one block per RUN line: group them by the number of RUN lines
        lines = max(1, len(reps) // repeat)
        sums = [{} for _ in range(repeat)]
        for i, rep in enumerate(reps[:lines * repeat]):
            for k, v in rep.items():
                sums[i // lines][k] = sums[i // lines].get(k, 0) + v
        for k in ('instructions', 'cycles', 'task-clock'):
            vals = [s[k] for s in sums if k in s]
            if vals:
                r[k.replace('-', '_')] = min(vals)
    with open(os.path.join(d, 'results.json'), 'w') as f:
        json.dump(results, f, indent=1, sort_keys=True)
    passed = sum(r['status'] == 'PASS' for r in results.values())
    print(f'{name}: {passed}/{len(results)} passed ({d}/results.json)')
    return results


def host_info():
    cpu = ''
    if os.path.exists('/proc/cpuinfo'):
        for line in open('/proc/cpuinfo'):
            if line.startswith('model name'):
                cpu = line.split(':', 1)[1].strip()
                break
    suite_rev = subprocess.run(['git', '-C', SUITE, 'rev-parse', 'HEAD'], capture_output=True, text=True).stdout.strip()
    clang = subprocess.run([CLANG, '--version'], capture_output=True, text=True).stdout.splitlines()[0]
    return {'date': time.strftime('%Y-%m-%d'), 'cpu': cpu, 'machine': platform.machine(),
            'kernel': platform.release(), 'clang': clang, 'suite': suite_rev,
            'subdirs': SUBDIRS, 'flags': f'-O{LEVEL} -stdlib=libc++', 'run_type': 'test'}


def geomean(xs):
    xs = [x for x in xs if x > 0]
    return math.exp(sum(math.log(x) for x in xs) / len(xs)) if xs else float('nan')


def compare(against, verbose, max_seconds, quick):
    slow = set(slow_programs(max_seconds))
    if quick:
        slow = set(n for n in json.load(open(against))['tests'] if n not in QUICK)
    with open(against) as f:
        ref = json.load(f)
    with open(os.path.join(tree('vcc'), 'results.json')) as f:
        vcc = json.load(f)
    rows, missing = [], {}
    for n, c in sorted(ref['tests'].items()):
        if c.get('status') != 'PASS' or n in slow:
            continue
        v = vcc.get(n)
        status = v['status'] if v else 'MISSING'
        if status != 'PASS' or 'instructions' not in v:
            missing.setdefault(status, []).append(n)
            continue
        rows.append((n, v['instructions'] / c['instructions'], v.get('cycles', 0) / c['cycles'],
                     v.get('text', 0) / c['text'] if c.get('text') else 0))
    rows.sort(key=lambda r: -r[1])
    print(f'{"program":56} {"instr":>7} {"cycles":>7} {".text":>7}   (vcc / clang -O{LEVEL})')
    for n, i, cy, t in rows if verbose else rows[:25]:
        print(f'{n.removeprefix("SingleSource/Benchmarks/"):56} {i:7.2f} {cy:7.2f} {t:7.2f}')
    if not verbose and len(rows) > 25:
        print(f'... {len(rows) - 25} more (-v)')
    print(f'\ncompared {len(rows)} programs; geomean vcc/clang: instructions {geomean([r[1] for r in rows]):.3f}, '
          f'cycles {geomean([r[2] for r in rows]):.3f} (reference cycles from {ref["host"]["cpu"]}), '
          f'.text {geomean([r[3] for r in rows]):.3f}')
    print(f'at or below clang in instructions: {sum(r[1] <= 1.0 for r in rows)}')
    for status, names in sorted(missing.items()):
        what = {'NOEXE': 'vcc did not compile', 'FAIL': 'wrong output or crash'}.get(status, status)
        print(f'{status} ({what}): {len(names)}' + (': ' + ' '.join(names) if verbose else ''))


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('cmd', choices=['build', 'run', 'compare', 'all'])
    ap.add_argument('name', nargs='?', choices=['clang', 'vcc'], default='vcc')
    ap.add_argument('-j', type=int, default=6)
    ap.add_argument('--repeat', type=int, default=1)
    ap.add_argument('--save', action='store_true', help='store the run as the clang reference')
    ap.add_argument('-O', dest='level', type=int, choices=[0, 1, 2], default=2)
    ap.add_argument('--against', help='the reference (default clang-OL.json)')
    ap.add_argument('--max-seconds', type=float, default=2.0,
                    help='leave out programs whose clang run took longer (default 2)')
    ap.add_argument('--all', action='store_true', help='every program, not the ten of QUICK')
    ap.add_argument('-v', action='store_true')
    a = ap.parse_args()
    global LEVEL
    LEVEL = a.level
    if a.cmd in ('build', 'all'):
        build(a.name, a.j)
    if a.cmd in ('run', 'all'):
        res = run(a.name, a.j, a.repeat, 0 if a.save else a.max_seconds, not (a.all or a.save))
        if a.save:
            keep = {n: {k: r[k] for k in ('status', 'instructions', 'cycles', 'task_clock', 'text') if k in r}
                    for n, r in res.items()}
            with open(reference(), 'w') as f:
                json.dump({'host': dict(host_info(), repeat=a.repeat, jobs=a.j), 'tests': keep}, f, indent=1, sort_keys=True)
                f.write('\n')
            print(f'saved {reference()}')
    if a.cmd in ('compare', 'all'):
        compare(a.against or reference(), a.v, a.max_seconds, not a.all)


if __name__ == '__main__':
    main()

#!/usr/bin/env python3
"""What each arm64 record clean-up pass changes (doc/quality/VIR-MIGRATION.md, "Order" step 1).

vpp counts per pass, with VCC_REC_STATS=1, the records it changes, removes or
adds in the functions VIR's lowering made (stderr: "vcc rec-pass: path=vir
pass=copies_1 runs=N changed=N removed=N added=N",
src/arch/a64/codegen/opt.cpp).  This harness runs vpp -c over TU sets twice,
at -O1 and at -O2, and prints per pass the records changed (changed + removed +
added) at each level, most active at -O2 first: the top of the table is what
VIR could do itself, a pass at the bottom only needs deleting.

  bench/record-passes.py [-j 3] [-n 300] [--set suites,kernel,sqlite] [--off FLAG] [--bin-dir DIR] [-v]

--off FLAG: the first run is -O2 FLAG (columns `off`, `on`), e.g.
-fno-redundant-extensions for what a VIR pass takes from the clean-ups.

Sets: `suites` (the vendored C suites, ccs/vcc tests: vcc, inline, gcc-torture,
tcc-tests2; always), `kernel` (the TUs of the configured kernel tree, KTREE of
bench/paths.py, a seeded random sample of -n, default 300), `sqlite` (the
amalgamation of work/sqlite, bench/sqlite/run.py).  A set that is not there is
reported and left out.  A TU that vpp rejects is counted and left out.

Columns: `O1` and `O2`, the two runs.  `-v` adds the changed/removed/added
split.
"""
import importlib.util, os, random, re, subprocess, sys
from collections import defaultdict
from concurrent.futures import ThreadPoolExecutor

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
args = sys.argv[1:]


def opt(name, default, conv=str):
    if name in args:
        k = args.index(name)
        v = conv(args[k + 1])
        del args[k:k + 2]
        return v
    return default


bin_dir = opt('--bin-dir', os.environ.get('VCC_BIN'))
if bin_dir:
    os.environ['VCC_BIN'] = os.path.abspath(bin_dir)
jobs = opt('-j', 3, int)
nkern = opt('-n', 300, int)
want = opt('--set', 'suites,kernel,sqlite').split(',')
off = opt('--off', None)	# --off FLAG: the first run is -O2 FLAG instead of -O1 (a pass's effect)
verbose = '-v' in args
if verbose:
    args.remove('-v')
if args:
    sys.exit(__doc__)

from work_dir import work_dir
LINUX = sys.platform == 'linux'
BUILD = os.environ.get('VCC_BUILD') or os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), 'build', 'linux/src' if LINUX else 'src')
WORK = work_dir()
KTREE = os.environ.get('VCC_KTREE') or f"{WORK}/build-{'linux' if LINUX else 'o0'}"
LLVM_BIN = os.environ.get('LLVM', '/usr') + '/bin'
R = os.path.dirname(HERE)
BIN = os.environ.get('VCC_BIN', BUILD)
VPP = os.environ.get('VPP', f'{BIN}/vpp')
T = f'{R}/src/test'
LINE = re.compile(rb'^vcc rec-pass: path=(\w+) pass=(\w+) runs=(\d+) changed=(\d+) removed=(\d+) added=(\d+)$')
MODES = [('O1', ['-O1']), ('O2', ['-O2'])]	# (the level after the TU's own -O)
COLS = [('O1', 'vir'), ('O2', 'vir')]	# (mode, path)
HEAD = ['O1', 'O2']
MODE_NAME = ['-O1', '-O2']
if off:
    MODE_NAME = [f'-O2 {off}', '-O2']
    # (vpp ignores an -f option it does not know: a misspelt one would compare the pass with itself)
    with open(f'{R}/src/include/frontend/c/cc.h') as h:
        known = set(re.findall(r'X\(\w+,\s*"([\w-]+)"', h.read()))
    if not re.fullmatch(r'-f(no-)?([\w-]+)', off) or re.fullmatch(r'-f(no-)?([\w-]+)', off)[2] not in known:
        sys.exit(f'record-passes: --off {off}: not an optimization of CC_OPTIMIZATIONS (frontend/c/cc.h)')
    if off in ('-fno-strict-aliasing', '-fstrict-aliasing'):
        # (LENIENT puts -fno-strict-aliasing on both sides: the comparison would show nothing)
        sys.exit(f'record-passes: --off {off}: LENIENT already compiles every TU with -fno-strict-aliasing, the baseline included')
    MODES[0] = ('O1', ['-O2', off])
    HEAD = ['off', 'on']
LENIENT = ['-w', '-Wno-error=implicit-function-declaration', '-Wno-error=implicit-int',
           '-Wno-error=int-conversion', '-Wno-error=incompatible-pointer-types', '-Wno-error=return-type',
           '-Wno-error=incompatible-function-pointer-types', '-fno-strict-aliasing', '-ffp-contract=off']


def suites():
    try:
        res = subprocess.run([LLVM_BIN + '/clang', '-print-resource-dir'], capture_output=True, text=True).stdout.strip() + '/include'
    except OSError:
        return None
    base = ['--target=aarch64-linux-gnu', '-nostdinc', '-I', f'{T}/rt/include', '-isystem', res,
            '-fno-PIE', '-fno-asynchronous-unwind-tables', '-fno-stack-protector', '-O2'] + LENIENT
    out = []
    for d in ('vcc', 'inline/gcc', 'inline/llvm', 'gcc-torture/execute', 'tcc-tests2'):
        p = f'{T}/{d}'
        if os.path.isdir(p):
            out += [(f'{d}/{f}', base + [f'{p}/{f}'], p) for f in sorted(os.listdir(p))
                    if f.endswith('.c') and (d != 'tcc-tests2' or re.match(r'\d+_', f))]
    return out


def kernel():
    if not os.path.isdir(KTREE):
        return None
    spec = importlib.util.spec_from_file_location('vccdiff', f'{HERE}/vcc-diff.py')
    m = importlib.util.module_from_spec(spec)
    sys.argv = sys.argv[:1]
    spec.loader.exec_module(m)
    tus = [(o, a) for o, a in m.tus() if re.search(r'\.c$', a[-1])]
    if not tus:
        return None
    random.Random(1).shuffle(tus)
    return [(o, a + ['-O2'], KTREE) for o, a in sorted(tus[:nkern])]


def sqlite():
    for d in ('st', 'b-vcc', 'b-clang', 'b-gcc'):
        p = f'{WORK}/sqlite/{d}'
        if os.path.exists(f'{p}/sqlite3.c'):
            return [('sqlite3.c', ['-O2', '-DSQLITE_OMIT_LOAD_EXTENSION', '-DSQLITE_THREADSAFE=0', '-I.', 'sqlite3.c'], p)]
    return None


def run1(job):
    """one TU in both modes: [{(path, pass): [runs, changed, removed, added]}, ...] or None per mode"""
    name, a, cwd = job
    res = []
    for mode, extra in MODES:
        env = dict(os.environ, VCC_REC_STATS='1')
        p = subprocess.run([VPP, '-c'] + a + extra + ['-o', os.devnull], cwd=cwd, env=env, capture_output=True)
        if p.returncode:
            res.append(None)
            continue
        d = {}
        for l in p.stderr.splitlines():
            m = LINE.match(l)
            if m:
                k = (m.group(1).decode(), m.group(2).decode())
                v = d.setdefault(k, [0, 0, 0, 0])
                for i in range(4):
                    v[i] += int(m.group(3 + i))
        res.append(d)
    return name, res


def run_set(name, tus):
    tot = {m: defaultdict(lambda: [0, 0, 0, 0]) for m, _ in MODES}
    ok = {m: 0 for m, _ in MODES}
    bad = {m: 0 for m, _ in MODES}
    with ThreadPoolExecutor(jobs) as ex:
        for _, res in ex.map(run1, tus):
            for (m, _), d in zip(MODES, res):
                if d is None:
                    bad[m] += 1
                    continue
                ok[m] += 1
                for k, v in d.items():
                    for i in range(4):
                        tot[m][k][i] += v[i]
    return tot, ok, bad


def table(name, tot, ok, bad):
    print(f'\n== {name}: {ok["O1"]} TUs compiled ({MODE_NAME[0]}), {ok["O2"]} ({MODE_NAME[1]}); '
          f'rejected: {bad["O1"]} / {bad["O2"]}')
    cols = [tot[m] for m, _ in COLS]
    keys = [(m, pth) for m, pth in COLS]

    def get(i, pas):
        return tot[keys[i][0]].get((keys[i][1], pas), [0, 0, 0, 0])

    passes = sorted({p for m in tot.values() for (_, p) in m})
    fn = passes and 'functions' in passes
    passes = [p for p in passes if p != 'functions']
    if fn:
        print('functions through the clean-ups: ' + ', '.join(f'{HEAD[i]} {get(i, "functions")[0]}' for i in range(len(COLS))))

    def chg(v):
        return v[1] + v[2] + v[3]
    passes.sort(key=lambda p: (-chg(get(1, p)), -chg(get(0, p)), p))
    print(f'{"pass":<15}' + ''.join(f'{h + " runs":>14}{h + " chg":>14}' for h in HEAD))
    for p in passes:
        row = f'{p:<15}'
        for i in range(len(COLS)):
            v = get(i, p)
            row += f'{v[0]:>14}{chg(v):>14}'
        print(row)
    if verbose:
        print('  split changed/removed/added:')
        for p in passes:
            print(f'  {p:<15}' + ''.join('{:>26}'.format('/'.join(map(str, get(i, p)[1:]))) for i in range(len(COLS))))


def main():
    if not os.path.exists(VPP):
        sys.exit(f'{VPP} not found (cmake --build --preset vcc, or --bin-dir)')
    gens = {'suites': suites, 'kernel': kernel, 'sqlite': sqlite}
    missing = []
    for name in want:
        if name not in gens:
            sys.exit(f'unknown set {name}')
        tus = gens[name]()
        if not tus:
            missing.append(name)
            continue
        sys.stdout.flush()
        table(name, *run_set(name, tus))
    if missing:
        print('\nsets not found: ' + ', '.join(missing))


main()

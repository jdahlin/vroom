#!/usr/bin/env python3
"""cxx-run.py: the C++ front end's code against clang's (doc/PLAN-cxx-sema.md S1d).

Each program of src/test/cxx/run, and each generated one (GENERATED below:
too large to keep as a file), is compiled twice for Linux arm64: by
clang++ -O2, and by vcc's driver (vpp -c: frontend/cplusplus, lowered to
C's AST, C's code generator and object writer; S1e) at each -O level asked
for, with the same flags.  Both are linked with the C suites' run time (src/test/rt) and run
under qemu-system-aarch64 with semihosting, as bench/vcc-ctests.py does;
the exit status and output must be clang's.  A program with
/* cxx-run-flags: -fexceptions */ needs the C++ run time: it is compiled
with RTTI, linked by clang++ against libstdc++ and the unwinder, and run
natively on arm64, else under qemu-aarch64 (as bench/vcc-eh.py); without
either it is skipped, and counted.  The functions and variables
the -O0 object defines are also clang -O0's, by name, binding (global,
local, weak), COMDAT group and visibility (hidden or protected; a test of
the export rules has /* cxx-run-flags: -fvisibility=hidden ... */).  A program of several translation units names the others in
/* cxx-run-units: FILE... */ (files of src/test/cxx/run/units, which hold
their headers too); /* cxx-run-vflags: F */ adds flags for vcc alone
(-fvir-cxx=only: every function built as VIR from the analysis;
cxx-run-refused: NAME one the direct lowering must decline); each compiler compiles them as the program and links
them with it.  /* cxx-run-local-names-differ: why */ compares only the
symbols that are not local; /* cxx-run-symbols-differ: why */ none at all
(vcc runs code where clang has constant data).

    bench/cxx-run.py [-j N] [-O LEVELS] [--vflags F] [--no-cache] [-v] [PATTERN]

Clang's answers are kept per program under a hash of the sources, flags,
run time and clang (OUT/oracle); a level whose vcc objects are byte for
byte ones that passed against that oracle passes without a link or a run
(OUT/pass).  vpp always compiles; --no-cache recomputes everything.

-O takes the levels as one argument (default 0123).  A program that vcc
does not compile is a failure with its reason.  A program named in
src/test/cxx/run/xfail.txt (NAME, a tab, vcc's first error) is expected to
fail at some level: it is counted, not a failure, and passing at every level
is an error (XPASS), so the fix removes its line.  old-*.cpp are the first
C++ front end's run programs (removed in 7283c431), most of them listed there.
"""
import hashlib, importlib.util, json, os, re, shlex, subprocess, sys
from multiprocessing import Pool

B = os.path.dirname(os.path.abspath(__file__))
spec = importlib.util.spec_from_file_location('ct', f'{B}/vcc-ctests.py')
ct = importlib.util.module_from_spec(spec)
spec.loader.exec_module(ct)
spec = importlib.util.spec_from_file_location('eh', f'{B}/vcc-eh.py')
eh = importlib.util.module_from_spec(spec)
spec.loader.exec_module(eh)

R = os.path.dirname(B)
TESTS = f'{R}/src/test/cxx/run'
VPP = ct.VPP
OUT = f'{ct.BUILD}/cxx-run'
NM = ct.llvm('llvm-nm')
READELF = ct.llvm('llvm-readelf')
TARGET = ['--target=aarch64-linux-gnu', '-nostdinc', '-fno-PIE',
          '-fno-asynchronous-unwind-tables', '-fno-stack-protector',
          '-mno-outline-atomics']
# the C run time's headers (src/test/rt/include, extern "C" for C++)
CXX = TARGET + ['-I', f'{ct.RT}/include', '-isystem', ct.RES,
                '-x', 'c++', '-std=c++20', '-fno-exceptions', '-fno-rtti', '-w']


def defined(obj):
    """name -> 'global', 'local' or 'weak' for each function and object
    defined, ' comdat' added when its section is in a COMDAT group (whatever
    its signature: clang's constructors share the C5 group)"""
    rc, out, err = ct.sh([NM, '--defined-only', obj])
    symbols = {}
    for line in out.decode().splitlines():
        parts = line.split()
        if len(parts) != 3 or parts[1].upper() not in 'TDRBWV':
            continue
        if parts[2].startswith('$') or parts[2].startswith('.'):
            continue
        binding = 'global' if parts[1].isupper() else 'local'
        if parts[1] in 'WV':
            binding = 'weak'
        symbols[parts[2]] = binding
    rc, out, err = ct.sh([READELF, '--section-groups', '--symbols', '--wide', obj])
    text = out.decode()
    grouped = set(re.findall(r'^\s*\[\s*(\d+)\]\s+\S', text.split('Symbol table')[0], re.M))
    for line in text.splitlines():
        parts = line.split()
        # (Num: Value Size Type Bind Vis Ndx Name; clang puts an inline
        # variable's guard in the variable's group, vcc in one of its own)
        if (len(parts) == 8 and parts[6] in grouped and parts[7] in symbols
                and not (parts[7].startswith('_ZGV') and not parts[7].startswith('_ZGVZ'))):
            symbols[parts[7]] += ' comdat'
    # the visibility of a symbol that is not default (-fvisibility=hidden,
    # a visibility attribute): ' hidden' or ' protected', so that the tests
    # of an export rule compare it with clang's
    for line in text.splitlines():
        parts = line.split()
        if len(parts) == 8 and parts[7] in symbols and parts[5] in ('HIDDEN', 'PROTECTED'):
            symbols[parts[7]] += ' ' + parts[5].lower()
    return symbols


HOSTED = None   # vcc-eh.py's arm64 target, for -fexceptions programs: set in main


def run_hosted(objs, elf):
    _, triple, _, libraries, prefix = HOSTED
    rc, _, err = ct.sh([eh.CXX, f'--target={triple}', '-no-pie'] + objs + libraries + ['-o', elf])
    if rc:
        return None, 'link: ' + ct.first_err(err.decode(errors='replace'))
    rc, out, err = ct.sh(prefix + [elf], timeout=20, stdin=subprocess.DEVNULL)
    said = err.decode(errors='replace').strip()
    if rc != 0 and said:
        run.said = said.splitlines()[0]
    return (rc, out.decode('latin-1')), None


def run(objs, elf, hosted):
    if hosted:
        return run_hosted(objs, elf)
    rc, err = ct.link(objs, elf)
    if rc:
        return None, 'link: ' + ct.first_err(err)
    rc, out, err = ct.qemu(elf, diagnostics=True)
    # qemu's own failures exit 1 like a program's check: keep what was said on
    # stderr beside the status, for the failure's line
    said = err.decode(errors='replace').strip()
    if rc != 0 and said:
        run.said = said.splitlines()[0]
    return (rc, out), None


def macro_parameters():
    """[cpp.replace]: a function-like macro with 70,000 parameters whose
    replacement list names parameters past 32,767 and 65,535 (the front end
    once kept a parameter's index in 16 bits), also as the operand of #"""
    n = 70000
    parameters = ','.join(f'p{i}' for i in range(n))
    arguments = ','.join(str(i % 7) for i in range(n))
    return (f'#define M({parameters}) \\\n'
            f'    (p1 + p32768 * 2 + p40001 * 3 + p65536 * 5 + p{n - 1} * 7 + \\\n'
            f'     (int)sizeof(#p65540 #p{n - 2}))\n'
            f'int main() {{\n    return (M({arguments})) & 255;\n}}\n')


ORACLE = ''   # what clang's answers depend on besides the program: set in main
NOCACHE = False


def passed_key(objs, key):
    """an -O level passes again when vcc's objects are byte for byte those
    that passed against the same oracle, run time and qemu CPU: the link and
    the run (most of the time) are left out, vpp always runs"""
    h = hashlib.sha1(('cxx-run-pass-v1 ' + key + ORACLE + os.environ.get('VCC_QEMU_CPU', 'max')).encode())
    for path in objs:
        with open(path, 'rb') as f:
            h.update(f.read())
    return h.hexdigest()


def oracle_key(src, units, cxx):
    """clang's answers (output, exit status, -O0 symbols) are a function of
    the sources, the flags, the C run time and clang itself"""
    h = hashlib.sha1(('cxx-run-oracle-v4 ' + ' '.join(cxx) + ORACLE).encode())
    paths = [os.path.realpath(p) for p in [src] + units]
    for path in paths:
        h.update(path.encode() + b'\0')
        with open(path, 'rb') as f:
            text = f.read()
        h.update(text)
        # (a test that includes another: its answers change with that file)
        for name in re.findall(rb'^\s*#\s*include\s*"([^"]+)"', text, re.M):
            included = os.path.realpath(
                os.path.join(os.path.dirname(path), name.decode()))
            if os.path.exists(included) and included not in paths:
                paths.append(included)
    return h.hexdigest()[:16]


SKIP = 'skipped'
GENERATED = {'generated-macro-parameters': macro_parameters}


def one(job):
    name, levels, vflags = job
    src = f'{TESTS}/{name}.cpp'
    wd = f'{OUT}/{name}'
    os.makedirs(wd, exist_ok=True)
    if name in GENERATED:
        src = f'{wd}/{name}.cpp'
        with open(src, 'w') as f:
            f.write(GENERATED[name]())
    results = []
    # /* cxx-run-flags: ... */ in the test: flags for both compilers, after
    # the common ones (-std=c++17 replaces -std=c++20)
    with open(src, errors='replace') as f:
        head = f.read(2000)
    found = re.search(r'cxx-run-flags:(.*?)\*/', head)
    cxx = CXX + (shlex.split(found.group(1)) if found else [])
    # /* cxx-run-vflags: ... */: flags for vcc alone (-fvir-cxx=only: every
    # function built straight from the analysis, else an error)
    found = re.search(r'cxx-run-vflags:(.*?)\*/', head)
    own = shlex.split(found.group(1)) if found else []
    # (--vflags -fvir-cxx=only stays: the driver takes the last mode)
    if '-fvir-cxx=only' in vflags:
        own = [x for x in own if not x.startswith('-fvir-cxx=')]
    vflags = vflags + own
    hosted = '-fexceptions' in cxx
    if hosted:
        if HOSTED is None:
            return name, [('ref', SKIP)]
        cxx = [a for a in cxx if a not in ('-fno-exceptions', '-fno-rtti',
                                          '-fno-asynchronous-unwind-tables')]
    found = re.search(r'cxx-run-units:(.*?)\*/', head)
    units = [f'{TESTS}/units/{u}' for u in (found.group(1).split() if found else [])]

    def others(compiler, flags, tag):
        """the other units' objects, or the first error"""
        objs = []
        for i, u in enumerate(units):
            o = f'{wd}/{tag}-unit{i}.o'
            rc, _, err = ct.sh([compiler] + cxx + flags + ['-c', u, '-o', o])
            if rc:
                return None, (err.decode().strip().splitlines() or ['exit %s' % rc])[-1]
            objs.append(o)
        return objs, None

    key = oracle_key(src, units, cxx)
    cache = f'{OUT}/oracle/{name}.json'
    expected = symbols = None
    try:
        with open(cache) as f:
            hit = json.load(f)
        if hit['key'] == key and not NOCACHE:
            expected, symbols = tuple(hit['expected']), hit['symbols']
    except (OSError, ValueError, KeyError):
        pass
    if expected is None:
        rc, _, err = ct.sh([ct.CL] + cxx + ['-O2', '-c', src, '-o', f'{wd}/ref.o'])
        objs, why = others(ct.CL, ['-O2'], 'ref')
        if rc or why:
            return name, [('ref', 'oracle: ' + (why or ct.first_err(err.decode())))]
        expected, why = run([f'{wd}/ref.o'] + objs, f'{wd}/ref.elf', hosted)
        if why:
            return name, [('ref', 'oracle ' + why)]
        rc, _, err = ct.sh([ct.CL] + cxx + ['-O0', '-c', src, '-o', f'{wd}/ref0.o'])
        symbols = defined(f'{wd}/ref0.o') if not rc else None
        os.makedirs(os.path.dirname(cache), exist_ok=True)
        with open(cache, 'w') as f:
            json.dump({'key': key, 'expected': list(expected), 'symbols': symbols}, f)
    for level in levels:
        o, elf = f'{wd}/O{level}.o', f'{wd}/O{level}.elf'
        # -fvir-cxx=only: the code generator must compile the prebuilt
        # functions, not walk their C bodies (-fvir-report says which)
        only = '-fvir-cxx=only' in vflags
        # /* cxx-run-refused: NAME */: the direct lowering must decline NAME
        refused = re.findall(r'cxx-run-refused:\s*(\S+)\s*\*/', head)
        report = []
        if only or (refused and '-fvir-cxx=only' in vflags):
            report = ['-fvir-report']
        rc, _, err = ct.sh([VPP] + cxx + vflags + report + [f'-O{level}', '-c', src, '-o', o])
        if rc:
            results.append((level, 'vcc: ' + (err.decode().strip().splitlines() or ['exit %s' % rc])[-1]))
            continue
        if only and b'prebuilt by the front end' not in err:
            results.append((level, 'vcc: -fvir-cxx=only and no function prebuilt'))
            continue
        built = [n for n in refused
                 if report and f'vir: {n}: not prebuilt'.encode() not in err]
        if built:
            results.append((level, f'vcc: {built[0]} not declined by the direct lowering'))
            continue
        objs, why = others(VPP, vflags + [f'-O{level}'], f'O{level}')
        if why:
            results.append((level, 'vcc: ' + why))
            continue
        ours = defined(o)
        wanted = symbols
        if 'cxx-run-symbols-differ' in head:
            wanted = None
        if wanted is not None and 'cxx-run-local-names-differ' in head:
            ours = {k: v for k, v in ours.items() if v != 'local'}
            wanted = {k: v for k, v in wanted.items() if v != 'local'}
        # (above -O0 an inlined static function may be gone)
        if level == '0' and wanted is not None and ours != wanted:
            missing = sorted(set(wanted) - set(ours))
            extra = sorted(set(ours) - set(wanted))
            bound = sorted(k for k in ours if k in wanted and ours[k] != wanted[k])
            results.append((level, f'symbols: missing {missing} extra {extra} binding {bound}'))
            continue
        pk = passed_key([o] + objs, key)
        pf = f'{OUT}/pass/{name}-O{level}'
        if not NOCACHE:
            try:
                with open(pf) as f:
                    if f.read() == pk:
                        results.append((level, None))
                        continue
            except OSError:
                pass
        run.said = ''
        got, why = run([o] + objs, elf, hosted)
        if why:
            results.append((level, why))
        elif got != expected:
            said = getattr(run, 'said', '')
            results.append((level, f'ran {got!r}, clang {expected!r}' + (f' (stderr: {said})' if said else '')))
        else:
            os.makedirs(os.path.dirname(pf), exist_ok=True)
            with open(pf, 'w') as f:
                f.write(pk)
            results.append((level, None))
    return name, results


VFLAGS = []


def start_worker(oracle, nocache, hosted):
    """what main sets, for the workers: they need not be forks of it"""
    global ORACLE, NOCACHE, HOSTED
    ORACLE, NOCACHE, HOSTED = oracle, nocache, hosted


def main():
    global ORACLE, NOCACHE, VFLAGS, HOSTED
    av = sys.argv[1:]
    jobs, levels, verbose, pattern = 6, '0123', False, ''
    while av:
        a = av.pop(0)
        if a == '-j':
            jobs = int(av.pop(0))
        elif a.startswith('-j'):
            jobs = int(a[2:])
        elif a == '-O':
            levels = av.pop(0)
        elif a == '--vflags':
            # flags for vcc alone (-fvir-cxx=only: doc/PLAN-cxx-vir.md)
            VFLAGS = shlex.split(av.pop(0))
        elif a == '--no-cache':
            NOCACHE = True
        elif a == '-v':
            verbose = True
        else:
            pattern = a
    if not os.path.exists(VPP):
        sys.exit(f'cxx-run: no {VPP} (cmake --build --preset vcc)')
    clang = subprocess.run([ct.CL, '--version'], capture_output=True, text=True).stdout
    ORACLE = ct.build_rt() + clang
    usable, unusable = eh.targets('aarch64')
    if usable:
        HOSTED = usable[0]
    for target, why in unusable:
        print(f'cxx-run: -fexceptions programs skipped: {target}: {why}')
    names = sorted([f[:-4] for f in os.listdir(TESTS)
                    if f.endswith('.cpp') and re.search(pattern, f)] +
                   [n for n in GENERATED if re.search(pattern, n + '.cpp')])
    xfail = {}
    with open(f'{TESTS}/xfail.txt') as f:
        for line in f:
            if line.strip() and not line.startswith('#'):
                n, _, why = line.rstrip('\n').partition('\t')
                xfail[n] = why
    passed = failed = expected = skipped = 0
    with Pool(jobs, start_worker, (ORACLE, NOCACHE, HOSTED)) as pool:
        for name, results in pool.imap(one, [(n, levels, VFLAGS) for n in names]):
            if results == [('ref', SKIP)]:
                skipped += 1
                continue
            if name in xfail:
                bad = [(lv, w) for lv, w in results if w is not None]
                # (xfail.txt lists -O0 symbol differences: any other failure, or a symbol
                # difference at another level, is a failure of its own)
                other = [(lv, w) for lv, w in bad
                         if str(lv) != '0' or not w.startswith('symbols:')]
                if other:
                    failed += 1
                    print(f'FAIL {name} -O{other[0][0]}: {other[0][1]} (xfail.txt covers -O0 symbols only)')
                elif bad:
                    expected += 1
                    if verbose:
                        print(f'XFAIL {name} -O{bad[0][0]}: {bad[0][1]}')
                else:
                    failed += 1
                    print(f'XPASS {name}: remove it from xfail.txt')
                continue
            for level, why in results:
                if why is None:
                    passed += 1
                    if verbose:
                        print(f'PASS {name} -O{level}')
                else:
                    failed += 1
                    print(f'FAIL {name} -O{level}: {why}')
    print(f'cxx-run: {passed} passed, {failed} failed, {expected} programs expected to fail, {skipped} skipped ({len(names)} programs, -O{levels})')
    sys.exit(1 if failed else 0)


if __name__ == '__main__':
    main()

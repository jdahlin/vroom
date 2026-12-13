#!/usr/bin/env python3
"""vcc-x86.py: the C test suites through vcc's x86-64 target (PLAN-x86.md).

  bench/vcc-x86.py [-j N] [-O L] [--suite gcc|tcc|vcc] [-v] [--show CAT] [--no-cache] [PAT]

Every test of vcc-ctests.py (gcc torture, tcc tests2, our own) is built for
x86_64-linux-gnu twice: by clang (the oracle) and by vcc, each linked by
clang against this host's glibc and run natively (an x86-64 Linux host).
vcc passes when its program prints what clang's prints and exits the same
way. By default vcc's side uses `vpp -S`, assembled by clang; --obj uses
the direct `vpp -c` path, and --objcmp compares both with clang's assembler.  The test runtime headers (src/test/rt/include) are used on
both sides, glibc behind them, with rt/assert.c's __rt_assert.

Failures by stage: emit (vpp fails; "not supported yet" names the plan
step), as (clang rejects vcc's assembly), link, run.  Clang's results are
cached in build/.../x86tests/ref (keyed by the source and flags). A signal
from the native reference is an explicit ref-runtime-fail exclusion with its
signal and stderr recorded; compiler/linker failures and execution timeouts
remain fatal oracle errors. A vcc
assembly text byte-identical to one that passed before passes again
without being assembled, linked or run (--no-cache runs all).
"""
import hashlib, importlib.util, json, os, re, shutil, signal, subprocess, sys, time
from collections import Counter, defaultdict
from multiprocessing import Pool
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from hostenv import BUILD

_spec = importlib.util.spec_from_file_location('ctests', os.path.join(os.path.dirname(os.path.abspath(__file__)), 'vcc-ctests.py'))
ct = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(ct)

CL = ct.CL
VPP = ct.VPP
OUT = f'{BUILD}/x86tests'
TGT = '--target=x86_64-linux-gnu'
BASE = [TGT, '-nostdinc', '-I', f'{ct.RT}/include', '-isystem', ct.RES, '-fno-PIE', '-O2']
BASE += os.environ.get('VCC_CFLAGS', '').split()	# e.g. -g -fasynchronous-unwind-tables (both compilers)
LINK = [CL, TGT, '-no-pie']
RTO = f'{OUT}/rt.o'
# Header corrections must invalidate references built with the old ABI declarations.
_header_hash = hashlib.sha1()
for _directory, _, _files in sorted(os.walk(f'{ct.RT}/include')):
    for _file in sorted(_files):
        _path = os.path.join(_directory, _file)
        _header_hash.update(os.path.relpath(_path, ct.RT).encode())
        with open(_path, 'rb') as _header:
            _header_hash.update(_header.read())
HEADER_HASH = _header_hash.hexdigest()
# tests that need what the x86-64 target or glibc does not give the same way
X86_SKIP = {}
# tests vtest runs the usual way: they read what malloc returns before writing it, and in one process the heap is not fresh
VTEST_USUAL = set()

def sh(cmd, timeout=60, **kw):
    return ct.sh(cmd, timeout=timeout, **kw)

def rt_obj():
    """rt/assert.c (__rt_assert), built by clang once per change"""
    src = f'{ct.RT}/assert.c'
    if not os.path.exists(RTO) or os.path.getmtime(RTO) < os.path.getmtime(src):
        os.makedirs(OUT, exist_ok=True)
        subprocess.run([CL, TGT, '-O2', '-c', src, '-o', RTO + '.tmp'], check=True)
        os.replace(RTO + '.tmp', RTO)

# --pie / --pic: vcc's side compiled -fPIE / -fPIC and linked -pie (clang's
# reference stays the -fno-PIE build: the behaviour is the same)
PIC = None
OBJ = False	# --obj: vcc's side by vpp -c
VOPT = '-O2'	# -O L: vcc's level (clang's reference stays -O2)
VFLAGS = []	# --vflags F: flags for vcc alone (-fvir-verify -fvir-check)

def link(objs, exe, pie=False):
    rc, _, err = sh((LINK[:-1] + ['-pie'] if pie else LINK) + objs + [RTO, '-lm', '-o', exe], timeout=60)
    return rc, err.decode(errors='replace')

def run(exe, diagnostics=False):
    rc, out, err = sh([exe], timeout=20, stdin=subprocess.DEVNULL)
    if not diagnostics and isinstance(rc, int) and rc < 0:
        rc = 128 - rc	# a signal as the shell reports it (abort: 134)
    result = (rc, out.decode('latin-1'))
    return (*result, err) if diagnostics else result

def native_reference_failure(rc, err):
    """A native test is the program under test, not an oracle tool process.

    Compiler/linker, QEMU and Node signals still go through oracle_error.
    Only the directly executed native reference has this runtime outcome.
    """
    if not isinstance(rc, int) or rc >= 0:
        return None
    try:
        name = signal.Signals(-rc).name
    except ValueError:
        name = 'signal ' + str(-rc)
    detail = err.decode(errors='replace') if isinstance(err, bytes) else err
    why = f'native reference terminated by {name} (return code {rc})'
    if detail.strip():
        why += ': ' + ct.first_err(detail)
    return {'skip': 'ref-runtime-fail', 'why': why, 'phase': 'native-run',
            'rc': rc, 'signal': name, 'stderr': detail}


def reference(suite, name, path, flags, wd):
    with open(path, 'rb') as source:
        src = source.read().decode('latin-1')
    # the path too: a test that prints __FILE__ changes when its file moves
    key = hashlib.sha1(('oracle-status-v4-native-runtime ' + os.path.relpath(path, ct.R) + ' ' + src + ' '.join(flags) + ' '.join(ct.CLFL) + ' '.join(BASE + LINK) + 'rt1 ' + HEADER_HASH).encode()).hexdigest()[:16]
    cf = f'{OUT}/ref/{suite}/{name}.json'
    try:
        with open(cf) as cache:
            r = json.load(cache)
        if r['key'] == key and 'error' not in r:
            return r
    except (OSError, ValueError, KeyError):
        pass
    r = {'key': key}
    timeout = ct.reference_timeout(path)
    rc, _, err = sh([CL] + BASE + ct.CLFL + flags + ['-c', path, '-o', f'{wd}/ref.o'], cwd=os.path.dirname(path), timeout=timeout)
    failure = ct.oracle_error(rc, err, 'compile', timeout)
    if failure:
        return dict(r, **failure)
    if rc:
        r['skip'] = 'clang-rejects'; r['why'] = ct.first_err(err.decode(errors='replace'))
    else:
        rc, err = link([f'{wd}/ref.o'], f'{wd}/ref')
        failure = ct.oracle_error(rc, err, 'link', 60)
        if failure:
            return dict(r, **failure)
        if rc:
            m = re.search(r'undefined (?:symbol|reference to) .?(\w+)', err)
            r['skip'] = 'ref-fail'; r['why'] = 'link: ' + (m.group(1) if m else ct.first_err(err))
        else:
            rc, out, err = run(f'{wd}/ref', diagnostics=True)
            runtime_failure = native_reference_failure(rc, err)
            if runtime_failure:
                r.update(runtime_failure)
                r['out'] = out
            else:
                failure = ct.oracle_error(rc, err, 'run', 20)
                if failure:
                    return dict(r, **failure)
                r['rc'] = rc; r['out'] = out
                if suite in ('gcc', 'vcc') and rc != 0:
                    r['skip'] = 'ref-fail'; r['why'] = f'clang build exits {rc}'
                else:
                    # a second run: output that changes from run to run (addresses under ASLR, uninitialized
                    # memory: ipa-sra-1, torture-matrix-2/-6) is no reference for vcc's
                    rc2, out2, _ = run(f'{wd}/ref', diagnostics=True)
                    if (rc2, out2) != (rc, out):
                        r['skip'] = 'ref-nondeterministic'; r['why'] = "clang's build prints something else each run"
    os.makedirs(os.path.dirname(cf), exist_ok=True)
    with open(cf, 'w') as cache:
        json.dump(r, cache)
    return r

def one(t):
    """one test, with the inline suite's known gaps (vcc-ctests.py INLINE_XFAIL)"""
    return ct.inline_xfail(*one_(t))

def plan(t):
    """what one test needs before vcc compiles it: (a final result or None, the context)"""
    suite, name, path = t
    src = open(path, 'rb').read().decode('latin-1')
    if suite == 'tcc' and name in ct.TCC_SKIP and ct.TCC_SKIP[name] != 'x86 asm':	# (those run here)
        return (t, 'skip', 'tcc-specific', ct.TCC_SKIP[name]), None
    if suite == 'gcc' and name in ct.GCC_SKIP:
        return (t, 'skip', 'compiler-specific', ct.GCC_SKIP[name]), None
    if name in X86_SKIP:
        return (t, 'skip', 'x86', X86_SKIP[name]), None
    flags = ct.suite_flags(suite, src)
    if name.startswith('76_dollars'):
        flags = ['-fdollars-in-identifiers']
    if suite == 'vcc' and re.search(r'/\*\s*vcc-noref:', src):
        return (t, 'skip', 'noref', 'no clang reference'), None
    wd = f'{OUT}/w/{suite}/{name}'
    os.makedirs(wd, exist_ok=True)
    cwd = os.path.dirname(path)
    ref = reference(suite, name, path, flags, wd)
    if 'error' in ref:
        return (t, 'error', ref['error'], ref['why']), None
    if 'skip' in ref:
        return (t, 'skip', ref['skip'], ref['why']), None
    # vcc's level (-O L) in place of BASE's -O2, before the test's own flags: its -O wins
    vfl = [VOPT if a == '-O2' else PIC if a == '-fno-PIE' and PIC else a for a in BASE] + ct.CLFL + flags + VFLAGS
    return None, {'t': t, 'wd': wd, 'cwd': cwd, 'ref': ref, 'vfl': vfl}

def one_(t):
    final, ctx = plan(t)
    if final:
        return final
    suite, name, path = t
    wd, cwd, ref, vfl = ctx['wd'], ctx['cwd'], ctx['ref'], ctx['vfl']
    if OBJ:
        # --obj: vpp -c (vcc's assembler and object writer), linked and run the same way
        rc, _, err = sh([VPP, '-c'] + vfl + [path, '-o', f'{wd}/vcc.o'], cwd=cwd)
        if rc:
            e = err.decode(errors='replace')
            return t, 'fail', 'emit', ct.first_err(e) if isinstance(rc, int) and rc > 0 else f'vpp: signal/timeout {rc}: ' + ct.first_err(e)
        open(f'{wd}/vcc.s', 'wb').write(open(f'{wd}/vcc.o', 'rb').read())	# (the pass key: the object's bytes)
    else:
        rc, _, err = sh([VPP, '-S'] + vfl + [path, '-o', f'{wd}/vcc.s'], cwd=cwd)
    if rc:
        e = err.decode(errors='replace')
        return t, 'fail', 'emit', ct.first_err(e) if isinstance(rc, int) and rc > 0 else f'vpp: signal/timeout {rc}: ' + ct.first_err(e)
    # (-fvir-verify and -fvir-check report on stderr and fall back)
    m = re.search(r'vir[^:]*: .*(verifier failures|allocation check).*', err.decode(errors='replace')) if VFLAGS else None
    if m:
        return t, 'fail', 'vir', m.group(0)[:150]
    pk = hashlib.sha1(open(f'{wd}/vcc.s', 'rb').read() + ref['key'].encode()).hexdigest()
    pf = f'{OUT}/pass{PIC or ""}{"-obj" if OBJ else ""}{VOPT if VOPT != "-O2" else ""}/{suite}/{name}'
    if not NOCACHE:
        try:
            if open(pf).read() == pk:
                shutil.rmtree(wd, ignore_errors=True)
                return t, 'pass', '', ''
        except OSError:
            pass
    rc, _, err = (0, b'', b'') if OBJ else sh([CL, TGT, '-c', f'{wd}/vcc.s', '-o', f'{wd}/vcc.o'])
    if rc:
        m = re.search(r'error: (.*)', err.decode(errors='replace'))
        return t, 'fail', 'as', re.sub(r'\d+', 'N', m.group(1)) if m else ct.first_err(err.decode(errors='replace'))
    rc, err = link([f'{wd}/vcc.o'], f'{wd}/vcc', pie=bool(PIC))
    if rc:
        m = re.search(r'undefined (?:symbol|reference to) .?(\w+)', err)
        return t, 'fail', 'link', 'undefined ' + m.group(1) if m else ct.first_err(err)
    rc, out = run(f'{wd}/vcc')
    if rc == ref['rc'] and out == ref['out']:
        os.makedirs(os.path.dirname(pf), exist_ok=True)
        open(pf, 'w').write(pk)
        shutil.rmtree(wd, ignore_errors=True)
        return t, 'pass', '', ''
    why = f'exit {rc} (clang {ref["rc"]})' if rc != ref['rc'] else 'output differs'
    open(f'{wd}/vcc.out', 'w').write(out); open(f'{wd}/ref.out', 'w').write(ref['out'])
    return t, 'fail', 'run', why

# --vtest: vcc's side built and run by two vtest processes for all tests (src/bin/vtest),
# not a compile, a link and a run process per test.  References and the pass cache are
# the same; vcc's side is -fno-PIE (vtest links -no-pie) unless --pie or --pic.
def plan_(t):
    return plan(t)

def vtest_ident(t):
    return f'{t[0]}__{t[1]}'.replace('/', '__')

def vtest_run(ts, j):
    """results like Pool.map(one, ts), from vtest"""
    VT = os.path.join(os.path.dirname(VPP), 'vtest')
    stamps = [('start', time.time())]
    def stamp(name):
        stamps.append((name, time.time()))
    with Pool(j, initializer=init, initargs=(NOCACHE, VFLAGS, VOPT)) as pool:
        planned = pool.map(plan_, ts, chunksize=1)
    stamp('plan (references)')
    results = {}
    jobs = []
    for t, (final, ctx) in zip(ts, planned):
        if final:
            results[t] = ct.inline_xfail(*final)
        else:
            jobs.append(ctx)
    wd = f'{OUT}/vtest{PIC or ""}{VOPT if VOPT != "-O2" else ""}'
    shutil.rmtree(wd, ignore_errors=True)
    os.makedirs(wd)
    # longest first (the previous run's build times): the slowest test then overlaps all the others
    try:
        times = json.load(open(f'{OUT}/vtest-times.json'))
    except (OSError, ValueError):
        times = {}
    jobs.sort(key=lambda c: -times.get(vtest_ident(c['t']), 1e9))
    with open(f'{wd}/manifest', 'w') as m:
        for c in jobs:
            m.write('\x1f'.join([vtest_ident(c['t']), c['cwd']] + c['vfl'] + [c['t'][2]]) + '\n')
    libs = [subprocess.run([CL, TGT, f'-print-file-name={l}'], capture_output=True, text=True).stdout.strip() for l in ('libm.so.6', 'libc.so.6')]
    link = [x for l in [RTO] + ([LIBGCC] if LIBGCC else []) + libs for x in ('--link', l)]
    r = subprocess.run([VT, 'build', f'{wd}/manifest', '-d', f'{wd}/o', '-j', str(j)] + (['--pie'] if PIC else []) + link)
    if r.returncode:
        sys.exit(f'vcc-x86: vtest build failed (exit {r.returncode})')
    stamp('vtest build')
    json.dump({l.split('\t')[0]: float(l.split('\t')[3]) for l in open(f'{wd}/o/build.tsv')}, open(f'{OUT}/vtest-times.json', 'w'))
    if os.environ.get('VTEST_TIMES'):
        for i, ms in sorted(((i, float(l.split('\t')[3])) for l in open(f'{wd}/o/build.tsv') for i in [l.split('\t')[0]]), key=lambda x: -x[1])[:8]:
            print(f'    slowest build: {ms:8.1f} ms  {i}', file=sys.stderr)
    built, built_ms = {}, {}
    for line in open(f'{wd}/o/build.tsv'):
        i, st, code, ms = line.split('\t')
        built[i] = st
        built_ms[i] = float(ms)
    todo, keys = [], {}
    for c in jobs:
        i = vtest_ident(c['t'])
        if built[i] != 'built':
            continue
        suite, name, _ = c['t']
        keys[i] = hashlib.sha1(open(f'{wd}/o/{i}.o', 'rb').read() + c['ref']['key'].encode()).hexdigest()
        pf = f'{OUT}/pass{PIC or ""}-obj{VOPT if VOPT != "-O2" else ""}/{suite}/{name}'
        try:
            if not NOCACHE and open(pf).read() == keys[i]:
                results[c['t']] = ct.inline_xfail(c['t'], 'pass', '', '')
                continue
        except OSError:
            pass
        todo.append(i)
    if todo:
        r = subprocess.run([VT, 'run', '-d', f'{wd}/o', '--timeout', '20000'] + todo)
        while r.returncode == 3:	# (a test closed or reopened stdout: vtest run saved its results, go on)
            r = subprocess.run([VT, 'run', '-d', f'{wd}/o', '--timeout', '20000', '--resume'] + todo)
        if r.returncode:
            sys.exit(f'vcc-x86: vtest run failed (exit {r.returncode}); rerun one test: gdb --args {VT} run -d {wd}/o ID')
    got = {}
    if todo:	# (named tests: vtest run wrote results-named.tsv; nothing ran when every test passed from the cache)
        for line in open(f'{wd}/o/results-named.tsv'):
            i, st, code, _ = line.split('\t')
            got[i] = (st, int(code))
    redo = []
    for c in jobs:
        t, i = c['t'], vtest_ident(c['t'])
        if t in results:
            continue
        err = open(f'{wd}/o/{i}.err', errors='replace').read()
        st, code = got.get(i, (built[i], 0))
        if st == 'unsupported' or t[1] in VTEST_USUAL:	# (thread-local storage, constructor priorities: the usual build)
            redo.append(t)
            continue
        if st == 'compile':
            results[t] = ct.inline_xfail(t, 'fail', 'emit', ct.first_err(err))
        elif st == 'link' or st == 'load':
            m = re.search(r'undefined (?:symbol|reference to) .?(\w+)|undefined symbol (\w+)', err)
            results[t] = ct.inline_xfail(t, 'fail', 'link', ('undefined ' + (m.group(1) or m.group(2))) if m else ct.first_err(err))
        elif VFLAGS and re.search(r'vir[^:]*: .*(verifier failures|allocation check).*', err):
            results[t] = ct.inline_xfail(t, 'fail', 'vir', re.search(r'vir[^:]*: .*(verifier failures|allocation check).*', err).group(0)[:150])
        elif st == 'timeout':
            results[t] = ct.inline_xfail(t, 'fail', 'run', 'timeout')
        else:
            rc = code if st == 'ok' else 128 + code	# (a signal as the shell reports it)
            out = open(f'{wd}/o/{i}.out', 'rb').read().decode('latin-1')
            ref = c['ref']
            if rc == ref['rc'] and out == ref['out']:
                suite, name, _ = t
                pf = f'{OUT}/pass{PIC or ""}-obj{VOPT if VOPT != "-O2" else ""}/{suite}/{name}'
                os.makedirs(os.path.dirname(pf), exist_ok=True)
                open(pf, 'w').write(keys[i])
                results[t] = ct.inline_xfail(t, 'pass', '', '')
            else:
                why = f'exit {rc} (clang {ref["rc"]})' if rc != ref['rc'] else 'output differs'
                open(f'{wd}/o/{i}.ref', 'w').write(ref['out'])
                results[t] = ct.inline_xfail(t, 'fail', 'run', why)
    if redo:
        with Pool(j, initializer=init, initargs=(NOCACHE, VFLAGS, VOPT)) as pool:
            for r in pool.map(one, redo, chunksize=1):
                results[r[0]] = r
    stamp('fallback + compare')
    if os.environ.get('VTEST_TIMES'):
        for (a, x), (b, y) in zip(stamps, stamps[1:]):
            print(f'  {b:22s} {y - x:6.2f} s', file=sys.stderr)
    return [results[t] for t in ts]

NOCACHE = False

# --fpcheck: every test compiled with -mgeneral-regs-only; a float use must fail cleanly
# (an error, not a crash), and the assembly of what compiles must name no vector or x87
# register nor an SSE/x87 instruction (the kernel traps on them)
FPREG = re.compile(r'%(?:[xyz]mm\d+|st\b|st\(\d\)|mm\d)')
FPOP = re.compile(r'^\t(?:f[a-z]+|(?:v?)(?:mov(?:ss|sd|aps|apd|ups|upd|dq[au]|q2dq)|cvt\w+|u?comis[sd]|(?:add|sub|mul|div|xor|and|or|sqrt|min|max)[ps][sd]|p(?:xor|and|or|add|sub|cmp|unpck|shuf|mov[dq]|ins|ext)\w*|ldmxcsr|stmxcsr))\b')

# --objcmp: the generated .s assembled by vasm and by clang -c, the objects compared byte
# for byte (vcc's assembler and object writer against LLVM MC, PLAN-x86.md X5/X6)
VASM = os.path.join(os.path.dirname(VPP), 'vasm')

def objcmp(t):
    suite, name, path = t
    wd = f'{OUT}/oc/{suite}/{name}'
    os.makedirs(wd, exist_ok=True)
    src = open(path, 'rb').read().decode('latin-1')
    flags = ct.suite_flags(suite, src)
    rc, _, err = sh([VPP, '-S'] + BASE + ct.CLFL + flags + [path, '-o', f'{wd}/vcc.s'], cwd=os.path.dirname(path))
    if rc:
        return t, 'skip', 'emit', ct.first_err(err.decode(errors='replace'))
    rc, _, err = sh([CL, TGT, '-c', f'{wd}/vcc.s', '-o', f'{wd}/ref.o'])
    failure = ct.oracle_error(rc, err, 'assemble', 60)
    if failure:
        return t, 'error', failure['error'], failure['why']
    if rc:
        return t, 'skip', 'clang-as', ct.first_err(err.decode(errors='replace'))
    rc, _, err = sh([VASM, TGT, f'{wd}/vcc.s', '-o', f'{wd}/vas.o'])
    if rc:
        e = err.decode(errors='replace')
        m = re.search(r'error: (.*)', e)
        return t, 'fail', 'vasm', (m.group(1) if m else ct.first_err(e))[:120]
    a, b = open(f'{wd}/ref.o', 'rb').read(), open(f'{wd}/vas.o', 'rb').read()
    if a != b:
        return t, 'fail', 'differs', f'{len(a)} vs {len(b)} bytes'
    rc, _, err = sh([VPP, '-c'] + BASE + ct.CLFL + flags + [path, '-o', f'{wd}/direct.o'], cwd=os.path.dirname(path))
    if rc:
        return t, 'fail', 'direct', ct.first_err(err.decode(errors='replace'))
    if open(f'{wd}/direct.o', 'rb').read() != b:
        return t, 'fail', 'direct-differs', 'record path differs from text assembly'
    shutil.rmtree(wd, ignore_errors=True)
    return t, 'pass', '', ''

# --vlink: the bare runtime (tests/rt: rt.c, start-x86.S, link-x86.ld, libgcc), static: clang's
# object linked by lld is the reference; vcc's (vpp -c) is linked by lld and by vlink, whose
# loaded images and program headers must be identical, and vlink's program is run
# (PLAN-x86.md X7, as VCC_LDCMP for arm64)
RTO86 = f'{OUT}/rt86'
LIBGCC = subprocess.run(['gcc', '-print-libgcc-file-name'], capture_output=True, text=True).stdout.strip() if shutil.which('gcc') else ''
VLINK = os.path.join(os.path.dirname(VPP), 'vlink')
LLD = os.path.join(os.path.dirname(CL), 'ld.lld')

def rt86():
    global RTO86
    if PIC:     # --vlink --pie/--pic: a static PIE (start-x86.S applies its R_X86_64_RELATIVE)
        RTO86 = f'{OUT}/rt86-pie'
    os.makedirs(RTO86, exist_ok=True)
    for src, o in (('rt.c', 'rt.o'), ('start-x86.S', 'start.o')):
        if not os.path.exists(f'{RTO86}/{o}') or os.path.getmtime(f'{RTO86}/{o}') < os.path.getmtime(f'{ct.RT}/{src}'):
            subprocess.run([CL, TGT, '-O2', PIC or '-fno-PIE', '-ffreestanding', '-fno-builtin', '-I', f'{ct.RT}/include', '-c',
                            f'{ct.RT}/{src}', '-o', f'{RTO86}/{o}'], check=True)
            subprocess.run([os.path.join(os.path.dirname(CL), 'llvm-objcopy'), '--weaken', f'{RTO86}/{o}'], check=True)

def link86(ld, objs, exe):
    rc, _, err = sh([ld, '-static'] + (['-pie', '--no-dynamic-linker'] if PIC else []) + ['-T', f'{ct.RT}/link-x86.ld', f'{RTO86}/start.o'] + objs + [f'{RTO86}/rt.o', LIBGCC, '-o', exe], timeout=60)
    return rc, err.decode(errors='replace')

def vlink1(t):
    suite, name, path = t
    if suite == 'tcc' and name in ct.TCC_SKIP and ct.TCC_SKIP[name] != 'x86 asm':
        return t, 'skip', 'tcc-specific', ct.TCC_SKIP[name]
    if suite == 'gcc' and name in ct.GCC_SKIP:
        return t, 'skip', 'compiler-specific', ct.GCC_SKIP[name]
    wd = f'{OUT}/vl/{suite}/{name}'
    os.makedirs(wd, exist_ok=True)
    cwd = os.path.dirname(path)
    src = open(path, 'rb').read().decode('latin-1')
    flags = ct.suite_flags(suite, src)
    fl = [PIC if a == '-fno-PIE' and PIC else a for a in BASE] + ct.CLFL + flags
    timeout = ct.reference_timeout(path)
    rc, _, err = sh([CL] + fl + ['-c', path, '-o', f'{wd}/ref.o'], cwd=cwd, timeout=timeout)
    failure = ct.oracle_error(rc, err, 'compile', timeout)
    if failure:
        return t, 'error', failure['error'], failure['why']
    if rc:
        return t, 'skip', 'clang-rejects', ct.first_err(err.decode(errors='replace'))
    rc, err = link86(LLD, [f'{wd}/ref.o'], f'{wd}/ref')
    failure = ct.oracle_error(rc, err, 'link', 60)
    if failure:
        return t, 'error', failure['error'], failure['why']
    if rc:
        m = re.search(r'undefined symbol: (\S+)', err)
        return t, 'skip', 'ref-fail', 'link: ' + (m.group(1) if m else ct.first_err(err))
    rrc, rout, err = run(f'{wd}/ref', diagnostics=True)
    runtime_failure = native_reference_failure(rrc, err)
    if runtime_failure:
        return t, 'skip', runtime_failure['skip'], runtime_failure['why']
    failure = ct.oracle_error(rrc, err, 'run', 20)
    if failure:	# (the bare static runtime: a reference that hangs there is no vlink question)
        return t, 'skip', 'ref-fail', 'bare runtime: ' + failure['why']
    if suite in ('gcc', 'vcc') and rrc != 0:
        return t, 'skip', 'ref-fail', f'clang build exits {rrc}'
    rc, _, err = sh([VPP, '-c'] + fl + [path, '-o', f'{wd}/vcc.o'], cwd=cwd)
    if rc:
        return t, 'skip', 'emit', ct.first_err(err.decode(errors='replace'))
    rc, err = link86(LLD, [f'{wd}/vcc.o'], f'{wd}/vcc.lld')
    if rc:
        return t, 'skip', 'lld', ct.first_err(err)
    rc, err = link86(VLINK, [f'{wd}/vcc.o'], f'{wd}/vcc.vl')
    if rc:
        return t, 'fail', 'vlink', ct.first_err(err)[:120]
    oc = os.path.join(os.path.dirname(CL), 'llvm-objcopy')
    sh([oc, '-O', 'binary', f'{wd}/vcc.lld', f'{wd}/l.bin']); sh([oc, '-O', 'binary', f'{wd}/vcc.vl', f'{wd}/v.bin'])
    if open(f'{wd}/l.bin', 'rb').read() != open(f'{wd}/v.bin', 'rb').read():
        return t, 'fail', 'image', 'loaded image differs from lld'
    rd = os.path.join(os.path.dirname(CL), 'llvm-readelf')
    ph = [[l.split() for l in subprocess.run([rd, '-lW', e], capture_output=True, text=True).stdout.splitlines()
           if l.strip()[:4] in ('LOAD', 'TLS ', 'GNU_', 'PHDR', 'NOTE')] for e in (f'{wd}/vcc.lld', f'{wd}/vcc.vl')]
    if ph[0] != ph[1]:
        return t, 'fail', 'phdrs', 'program headers differ from lld'
    rc, out = run(f'{wd}/vcc.vl')
    if rc != rrc or out != rout:
        return t, 'fail', 'run', f'exit {rc} (clang {rrc})' if rc != rrc else 'output differs'
    shutil.rmtree(wd, ignore_errors=True)
    return t, 'pass', '', ''

def fpcheck(t):
    suite, name, path = t
    wd = f'{OUT}/fp/{suite}/{name}'
    os.makedirs(wd, exist_ok=True)
    src = open(path, 'rb').read().decode('latin-1')
    flags = ct.suite_flags(suite, src)
    rc, _, err = sh([VPP, '-S'] + BASE + ct.CLFL + flags + ['-mgeneral-regs-only', path, '-o', f'{wd}/vcc.s'], cwd=os.path.dirname(path))
    if rc:
        e = err.decode(errors='replace')
        return t, ('pass' if isinstance(rc, int) and 0 < rc < 128 else 'fail'), 'rejects', ct.first_err(e)
    bad = []
    for ln in open(f'{wd}/vcc.s', errors='replace'):
        if FPREG.search(ln) or FPOP.match(ln):
            bad.append(ln.strip())
    shutil.rmtree(wd, ignore_errors=True)
    if bad:
        return t, 'fail', 'fp', bad[0]
    return t, 'pass', 'clean', ''

def init(nocache, vflags, vopt='-O2'):
    global NOCACHE, VFLAGS, VOPT
    NOCACHE, VOPT = nocache, vopt
    VFLAGS = vflags	# (workers need not be forks of this process)

if __name__ == '__main__':
    av = [part for arg in sys.argv[1:]
          for part in (('-j', arg[2:]) if re.fullmatch(r'-j[0-9]+', arg) else (arg,))]
    j, suite, show, verbose = 6, None, None, False
    nocache = '--no-cache' in av
    av = [a for a in av if a != '--no-cache']
    if '-v' in av: verbose = True; av.remove('-v')
    fpmode = '--fpcheck' in av
    ocmode = '--objcmp' in av
    vlmode = '--vlink' in av
    vtmode = '--vtest' in av
    av = [a for a in av if a not in ('--fpcheck', '--objcmp', '--vlink', '--vtest')]
    for o, f in (('--pie', '-fPIE'), ('--pic', '-fPIC')):
        if o in av: PIC = f; av.remove(o)
    if vlmode:
        rt86()
    if '--obj' in av: OBJ = True; av.remove('--obj')
    for a in list(av):
        if re.fullmatch(r'-O[0-3sz]', a): VOPT = a; av.remove(a)
    for opt in ('-j', '--suite', '--show', '--vflags', '-O'):
        if opt in av:
            k = av.index(opt); v = av[k + 1]; del av[k:k + 2]
            if opt == '-j': j = int(v)
            elif opt == '-O': VOPT = '-O' + v
            elif opt == '--suite': suite = v
            elif opt == '--vflags': VFLAGS = v.split()
            else: show = v
    pat = av[0] if av else None
    ts = ct.tests(suite, pat)
    if not ts:
        sys.exit('no tests matched the requested suite/pattern')
    t0 = time.time()
    rt_obj()
    if vtmode:
        NOCACHE = nocache
        res = vtest_run(ts, j)
    else:
      with Pool(j, initializer=init, initargs=(nocache, VFLAGS, VOPT)) as pool:
        res = pool.map(fpcheck if fpmode else objcmp if ocmode else vlink1 if vlmode else one, ts, chunksize=1)
    by = defaultdict(Counter)
    whys = defaultdict(Counter)
    for (s, n, _), st, cat, why in res:
        by[s][st] += 1
        if st != 'pass' or fpmode:
            by[s][f'{st}:{cat}'] += 1
            whys[(st, cat)][why] += 1
        if verbose and st in ('fail', 'error'):
            print(f'{st.upper()} {cat:5s} {s}/{n}: {why}')
        if show and st != 'pass' and cat == show:
            print(f'{st} {cat} {s}/{n}: {why}')
    for (st, cat), c in sorted(whys.items()):
        if st in ('fail', 'error') or verbose:
            print(f'--- {st} {cat}: {sum(c.values())}')
            for w, k in c.most_common(int(os.environ.get('SHOW', 8))):
                print(f'  {k:4d}  {w[:150]}')
    tot = Counter()
    for s in sorted(by):
        tot.update(by[s])
    for s, c in sorted(by.items()) + [('all', tot)]:
        run_ = c['pass'] + c['fail'] + c['error']
        det = ' '.join(f'{k}={v}' for k, v in sorted(c.items()) if ':' in k)
        xf = f', {c["xfail"]} xfail' if c['xfail'] else ''
        print(f'{s:4s} {c["pass"]}/{run_} pass ({100 * c["pass"] / max(run_, 1):.1f}%){xf}, {c["skip"]} skipped   {det}')
    print(f'{time.time() - t0:.1f} s')
    sys.exit(1 if tot['fail'] or tot['error'] else 0)

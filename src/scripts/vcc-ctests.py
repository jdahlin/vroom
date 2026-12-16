#!/usr/bin/env python3
"""vcc-ctests.py: run vendored C compiler test suites through vcc.

REDUCED: only the macOS job still uses this runner (vtest, the runner of every other
host, links with a glibc loader and cannot be built on macOS; doc/PLAN-tests.md T9).
On Linux use `vtest suite vcc|gcc|tcc|inline|alias`.  The helpers other scripts share
are in ctests_lib.py.

  src/scripts/vcc-ctests.py [-j N] [-O LEVEL] [--vflags FLAGS] [--suite gcc|tcc|vcc|inline] [--fe] [--cpu QEMU_CPU] [-v] [--show CAT] [PAT]

Suites (src/test/, see the README there):
  gcc  gcc.c-torture/execute: exits 0 on success, abort()s on failure
  tcc  tinycc tests2: prints output, compared with clang's (and tcc's .expect)
  inline  inlining and IPA tests: gcc.dg/ipa, gcc.dg/torture, c-c++-common and
       llvm-test-suite run tests (src/test/inline): as gcc, output vs clang's
  vcc  our own regression tests (src/test/vcc): exit 0 (or abort()) and
       print what clang's build prints.  Comments in a test steer the runner:
         /* vcc-flags: -std=c23 ... */   extra flags for both compilers
         /* vcc-noref: reason */         clang rejects it (a GNU extension): no
                                         reference, vcc must exit 0 silently
         /* vcc-threads-same */          -S output must be the same with
                                         VCC_THREADS=1 and 8 (four builds)
         /* vcc-skip-vflags: F */        not run when --vflags has F
         /* vcc-timeout: S */            vcc's compile must finish in S seconds
         /* vcc-ref-timeout: S */        clang reference limit (1..600; default 60)
                                         (default 60): a bound on compile time
                                         (vcc-timeout times $VCC_TIMEOUT_SCALE,
                                         for a sanitizer build)
         /* vcc-xfail: TODO item */      known vcc bug: a failure is counted as
                                         xfail, a pass as XPASS (an error: drop
                                         the marker in the commit that fixes it)
       A clang build that does not exit 0 is a broken test (fail:test).

Exit status 1 when anything fails or XPASSes.

Every test is built twice: by clang (the oracle) and by vcc (v++ -c), each
linked with the bare-metal runtime in src/test/rt (built by clang) and
run under qemu-system-aarch64 -M virt with semihosting.  vcc passes when its
binary prints what clang's prints and exits with the same status (0 for gcc).

Skips: tcc tests tied to tcc itself (flags, bounds checker, other arches),
tests clang rejects (clang-rejects), and tests whose clang build does not
pass on this runtime (ref-fail: no libc function, no long double runtime,
file I/O ...).  vcc failures are sorted by stage: fe (v++ -fsyntax-only),
fp (floating point the emitter rejects), emit, link, opt (an
undefined link_error/link_failure: the test checks that the optimizer removed
a call, and vcc has no such pass), run.

-O1, -O3, ...: vcc's level (default -O2, VIR; -O1 is the direct emitter, doc/OPTIMIZATION.md); a
test's own -O flags still win, and clang's reference stays at -O2.  --vflags 'FLAGS': more
flags for vcc alone (-fvir-check, -fvir-passes=..., -fno-rotate-loops).
--fe stops after the front end (no code, no qemu): fe pass rate only.
Clang reference results are cached in build/src/ctests/ref (keyed by the
source, its path, flags and runtime), so a rerun only builds and runs vcc's side.  A vcc object byte-identical
to one that passed before (build/src/ctests/pass, keyed by the object, the
runtime and the reference) is not linked or run again; --no-cache runs all.
"""
import difflib, hashlib, json, os, re, shutil, subprocess, sys, time
from collections import Counter, defaultdict
from multiprocessing import Pool
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
LINUX = sys.platform == 'linux'
BUILD = os.environ.get('VCC_BUILD') or os.path.join(os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))), 'build', 'linux/src' if LINUX else 'src')
LLVM_BIN = os.environ.get('LLVM', '/usr') + '/bin'
from ctests_lib import *	# the shared helpers: flags, test discovery, qemu, link, runtime
from ctests_lib import TMO_SCALE, OUT, RES

def suite_flags(suite, src):
    """a test's own flags for both compilers: its dg options (the inline and alias suites':
    what clang understands too) or its vcc-flags"""
    if suite == 'gcc':
        return dg_flags(src)
    if suite in ('inline', 'alias'):
        return [f for f in dg_flags(src) if INLINE_FLAGS.match(f)]
    if suite == 'vcc':
        return exec_marks(src)[0]
    return []

def reference(suite, name, path, flags, rthash, wd):
    with open(path, 'rb') as source:
        src = source.read().decode('latin-1')
    # the path too: a test that prints __FILE__ changes when its file moves
    rel = os.path.relpath(path, R)
    key = hashlib.sha1(('oracle-status-v2 ' + rel + ' ' + src + ' '.join(flags) + rthash + ' '.join(CLFL)).encode()).hexdigest()[:16]
    cf = f'{OUT}/ref/{suite}/{name}.json'
    try:
        with open(cf) as cache:
            r = json.load(cache)
        if r['key'] == key and 'error' not in r:
            return r
    except (OSError, ValueError, KeyError):
        pass
    r = {'key': key}
    if suite == 'vcc' and re.search(r'/\*\s*vcc-noref:', src):
        r['rc'] = 0; r['out'] = ''
        return r
    timeout = reference_timeout(path)
    rc, _, err = sh([CL] + BASE + CLFL + flags + ['-c', path, '-o', f'{wd}/ref.o'], cwd=os.path.dirname(path), timeout=timeout)
    failure = oracle_error(rc, err, 'compile', timeout)
    if failure:
        return dict(r, **failure)
    if rc:
        r['skip'] = 'clang-rejects'; r['why'] = first_err(err.decode(errors='replace'))
    else:
        rc, err = link([f'{wd}/ref.o'], f'{wd}/ref.elf')
        failure = oracle_error(rc, err, 'link', 60)
        if failure:
            return dict(r, **failure)
        if rc:
            m = re.search(r'undefined symbol: (\S+)', err)
            r['skip'] = 'ref-fail'; r['why'] = 'link: ' + (m.group(1) if m else first_err(err))
        else:
            rc, out, err = qemu(f'{wd}/ref.elf', diagnostics=True)
            failure = oracle_error(rc, err, 'run', 20)
            if failure:
                return dict(r, **failure)
            r['rc'] = rc; r['out'] = out
            if suite in ('gcc', 'vcc', 'inline', 'alias') and rc != 0:
                r['skip'] = 'ref-fail'; r['why'] = f'clang build exits {rc}'
                if err.strip():
                    r['why'] += ': ' + first_err(err.decode(errors='replace'))
            elif suite == 'tcc':
                exp = f'{os.path.dirname(path)}/{name}.expect'
                r['expect_ok'] = os.path.exists(exp) and norm(open(exp, errors='replace').read()) == norm(out)
    os.makedirs(os.path.dirname(cf), exist_ok=True)
    with open(cf, 'w') as cache:
        json.dump(r, cache)
    return r

def inline_xfail(t, st, cat, why):
    """the result of an inline-suite test, with its known gaps (INLINE_XFAIL) applied"""
    if t[0] == 'inline' and t[1] in INLINE_XFAIL:
        xf = INLINE_XFAIL[t[1]]
        if st == 'fail':
            return t, 'xfail', cat, f'{xf} [{why}]'
        if st == 'pass':
            return t, 'fail', 'xpass', f'passes now: remove it from INLINE_XFAIL ({xf})'
    return t, st, cat, why

def one(t):
    t, st, cat, why = inline_xfail(*one_(t))
    if st == 'xfail' or t[0] != 'vcc':
        return t, st, cat, why
    _, xf = exec_marks(open(t[2], 'rb').read().decode('latin-1'))
    if st == 'skip' and cat not in ('vflags', 'vtest-only'):	# our tests must run on clang: a skip is a broken test
        return t, 'fail', 'test', f'{cat}: {why}'
    if xf and st == 'fail':
        return t, 'xfail', cat, f'{xf} [{why}]'
    if xf and st == 'pass':
        return t, 'fail', 'xpass', f'passes now: remove vcc-xfail ({xf})'
    return t, st, cat, why

# src/test/vcc programs only `vtest suite vcc` runs (hosted: stdin, run arguments, the C library)
VTEST_ONLY = {'stdio-native', 'vtest-stdin-args'}


def one_(t):
    suite, name, path = t
    src = open(path, 'rb').read().decode('latin-1')
    if suite == 'tcc' and name in TCC_SKIP:
        return t, 'skip', 'tcc-specific', TCC_SKIP[name]
    if suite == 'gcc' and name in GCC_SKIP:
        return t, 'skip', 'compiler-specific', GCC_SKIP[name]
    if suite == 'inline' and name in INLINE_SKIP:
        return t, 'skip', 'compiler-specific', INLINE_SKIP[name]
    if suite == 'vcc' and name in VTEST_ONLY:
        return t, 'skip', 'vtest-only', 'hosted programs that need the C library (stdin, freopen): run by vtest, not by the bare-metal runtime here'
    if suite == 'vcc':
        m = re.search(r'/\*\s*vcc-skip-vflags:(.*?)\*/', src)
        if m and set(m.group(1).split()) & set(VFLAGS):
            return t, 'skip', 'vflags', ' '.join(m.group(1).split())
    flags = suite_flags(suite, src)
    m = re.search(r'/\*\s*vcc-timeout:\s*(\d+)\s*\*/', src) if suite == 'vcc' else None
    tmo = int(m.group(1)) * TMO_SCALE if m else 60
    if name.startswith('76_dollars'):
        flags = ['-fdollars-in-identifiers']
    wd = f'{OUT}/w{VSFX}/{suite}/{name}'
    os.makedirs(wd, exist_ok=True)
    cwd = os.path.dirname(path)
    vfl = BASE + [VOPT] + CLFL + flags + VFLAGS   # the same flags as clang (vxx ignores what it does not know), at vcc's level
    if FE_ONLY:
        timeout = reference_timeout(path)
        rc, _, err = sh([CL, '-fsyntax-only'] + BASE + CLFL + flags + [path], cwd=cwd, timeout=timeout)
        failure = oracle_error(rc, err, 'compile', timeout)
        if failure:
            return t, 'error', failure['error'], failure['why']
        if rc:
            return t, 'skip', 'clang-rejects', first_err(err.decode(errors='replace'))
        rc, _, err = sh([VXX, '-fsyntax-only'] + vfl + [path], cwd=cwd, timeout=tmo)
        return (t, 'pass', '', '') if rc == 0 else (t, 'fail', 'fe', first_err(err.decode(errors='replace')))
    ref = reference(suite, name, path, flags, RTHASH, wd)
    if 'error' in ref:
        return t, 'error', ref['error'], ref['why']
    if 'skip' in ref:
        return t, 'skip', ref['skip'], ref['why']
    rc, _, err = sh([VXX, '-c'] + vfl + [path, '-o', f'{wd}/vcc.o'], cwd=cwd, timeout=tmo)
    if rc == 70:  # vcc's internal error (common/fail.h): a bug in vcc, whatever the input
        return t, 'fail', 'internal', first_err(err.decode(errors='replace'))
    if rc:
        rc2, _, err2 = sh([VXX, '-fsyntax-only'] + vfl + [path], cwd=cwd, timeout=tmo)
        if rc2:
            return t, 'fail', 'fe', first_err(err2.decode(errors='replace'))
        e = err.decode(errors='replace')
        cat = 'fp' if re.search(r'floating point|long double', e) else 'emit'
        return t, 'fail', cat, first_err(e) if isinstance(rc, int) and rc > 0 else f'v++: signal/timeout {rc}: ' + first_err(e)
    if suite == 'vcc' and re.search(r'/\*\s*vcc-threads-same\s*\*/', src):
        outs = []
        for k, n in enumerate(['1', '8', '8', '8']):
            rc, _, err = sh([VXX, '-S'] + vfl + [path, '-o', f'{wd}/vcc{k}.s'], cwd=cwd, timeout=tmo, env=dict(os.environ, VCC_THREADS=n))
            if rc:	# (a failed run is not a difference: say what it was)
                return t, 'fail', 'emit', f'VCC_THREADS={n}: v++ -S {rc}: ' + first_err(err.decode(errors='replace'))
            outs.append(open(f'{wd}/vcc{k}.s', 'rb').read())
        if len(set(outs)) != 1:	# (the first lines that differ, for a difference CI alone sees)
            other = next(o for o in outs if o != outs[0])
            diff = [l for l in difflib.unified_diff(outs[0].decode(errors='replace').splitlines(),
                                                     other.decode(errors='replace').splitlines(), 'THREADS=1', 'THREADS=8', n=1, lineterm='')][2:14]
            return t, 'fail', 'emit', 'assembly differs between VCC_THREADS=1 and 8: ' + ' | '.join(diff)
    # an object byte-identical to one that passed before (same runtime, same
    # reference) passes again: no link, no qemu (they are ~90% of the time)
    pk = hashlib.sha1(open(f'{wd}/vcc.o', 'rb').read() + (RTHASH + ref['key'] + os.environ.get('VCC_QEMU_CPU', 'max')).encode()).hexdigest()
    pf = f'{OUT}/pass{VSFX}/{suite}/{name}'
    if not NOCACHE:
        try:
            if open(pf).read() == pk:
                shutil.rmtree(wd, ignore_errors=True)
                return t, 'pass', '', ''
        except OSError:
            pass
    rc, err = link([f'{wd}/vcc.o'], f'{wd}/vcc.elf')
    if rc:
        m = re.search(r'undefined symbol: (\S+)', err)
        if m and re.match(r'link_(error|failure)', m.group(1)):
            return t, 'fail', 'opt', 'undefined ' + m.group(1)
        return t, 'fail', 'link', 'undefined ' + m.group(1) if m else first_err(err)
    rc, out, err = qemu(f'{wd}/vcc.elf', os.environ.get('VCC_QEMU_CPU', 'max'), diagnostics=True)
    if rc == ref['rc'] and out == ref['out']:
        os.makedirs(os.path.dirname(pf), exist_ok=True)
        open(pf, 'w').write(pk)
        shutil.rmtree(wd, ignore_errors=True)
        return t, 'pass', '', ''
    why = f'exit {rc} (clang {ref["rc"]})' if rc != ref['rc'] else 'output differs'
    # qemu's own failures (no memory for the guest, ...) exit 1 like a program's
    # check: what it or the guest wrote to stderr tells them apart
    said = err.decode(errors='replace').strip()
    if said:
        why += ': ' + said.splitlines()[0]
    open(f'{wd}/vcc.out', 'w').write(out); open(f'{wd}/ref.out', 'w').write(ref['out'])
    return t, 'fail', 'run', why

VOPT, VSFX, VFLAGS = '-O2', '', []	# vcc's level and flags; the work and pass directories of another level get its name

def init(fe, rth, nocache=False, vopt='-O2', vflags=()):
    global FE_ONLY, RTHASH, NOCACHE, VOPT, VSFX, VFLAGS
    FE_ONLY, RTHASH, NOCACHE, VOPT, VFLAGS = fe, rth, nocache, vopt, list(vflags)
    VSFX = '' if vopt == '-O2' else vopt

if __name__ == '__main__':
    av = [part for arg in sys.argv[1:]
          for part in (('-j', arg[2:]) if re.fullmatch(r'-j[0-9]+', arg) else (arg,))]
    j, suite, show, verbose = 6, None, None, False
    fe = '--fe' in av
    nocache = '--no-cache' in av
    av = [a for a in av if a not in ('--fe', '--no-cache')]
    vopt = next((a for a in av if re.fullmatch(r'-O[0-9sgz]?|-Ofast', a)), '-O2')
    av = [a for a in av if not re.fullmatch(r'-O[0-9sgz]?|-Ofast', a)]
    if '-v' in av: verbose = True; av.remove('-v')
    if '--cpu' in av:	# vcc's binaries run on this qemu CPU (cortex-a53: no LSE); clang's on max
        k = av.index('--cpu'); os.environ['VCC_QEMU_CPU'] = av[k + 1]; del av[k:k + 2]
    vflags = []
    for opt in ('-j', '--suite', '--show', '--vflags'):
        if opt in av:
            k = av.index(opt); v = av[k + 1]; del av[k:k + 2]
            if opt == '-j': j = int(v)
            elif opt == '--suite': suite = v
            elif opt == '--vflags': vflags = v.split()
            else: show = v
    pat = av[0] if av else None
    rth = build_rt()
    ts = tests(suite, pat)
    if not ts:
        sys.exit('no tests matched the requested suite/pattern')
    t0 = time.time()
    with Pool(j, initializer=init, initargs=(fe, rth, nocache, vopt, vflags)) as pool:
        res = pool.map(one, ts, chunksize=1)
    by = defaultdict(Counter)
    whys = defaultdict(Counter)
    for (s, n, _), st, cat, why in res:
        by[s][st] += 1
        if verbose and st == 'xfail':
            print(f'XFAIL {cat:5s} {s}/{n}: {why}')
        if st != 'pass':
            by[s][f'{st}:{cat}'] += 1
            whys[(st, cat)][why] += 1
        if st in ('fail', 'error'):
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
        c = by[s]; tot.update(c)
    for s, c in sorted(by.items()) + [('all', tot)]:
        run = c['pass'] + c['fail'] + c['error']
        det = ' '.join(f'{k}={v}' for k, v in sorted(c.items()) if ':' in k)
        xf = f', {c["xfail"]} xfail' if c['xfail'] else ''
        print(f'{s:4s} {c["pass"]}/{run} pass ({100 * c["pass"] / max(run, 1):.1f}%){xf}, {c["skip"]} skipped   {det}')
    if suite in (None, 'tcc') and not fe:
        bad = [n for (s, n, _), st, cat, _ in res if s == 'tcc' and st not in ('skip', 'error')
               and not json.load(open(f'{OUT}/ref/tcc/{n}.json')).get('expect_ok')]
        if bad:
            print(f'note: clang+rt output differs from tcc .expect for {len(bad)}: {" ".join(bad[:12])}')
    print(f'{time.time() - t0:.1f} s (vcc {" ".join([vopt] + vflags)})')
    sys.exit(1 if tot['fail'] or tot['error'] else 0)

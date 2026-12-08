#!/usr/bin/env python3
"""vcc-abi.py: cross-compiler calls (TODO.md T2), Linux under qemu or the Darwin host.

  bench/vcc-abi.py [-v] [--vflags FLAGS] [--host | --target wasm64|wasm32|x86_64|win64 [--vlink] [--vir]] [PAT]

--generated dispatches to vcc-abi-generated.py for the pinned GCC/LLVM
cross-call generators. It accepts --count, --start, --suite, -j and Linux
--target triples (or x86_64). See that harness's --help for coverage.

A caller comment `/* abi-targets: linux; reason */` requires the fixture only
on Linux; other targets report the explicit contract exclusion, never a pass.

Every src/test/abi/NAME/ has caller.c (main, the checks) and callee.c
(the functions it calls, and callbacks into the caller); a header there is
on the include path. Each half can specify extra compiler options with
`/* vcc-flags: ... */`, as in the C runtime suite.
Each half is built by clang and by vcc, and all four
combinations are linked with the bare-metal runtime (tests/rt) and run as
bench/vcc-ctests.py does.  A test passes when every combination exits 0
and prints what clang x clang prints; clang x clang failing is a broken
test.  A line `/* vcc-xfail: TODO item */` in caller.c marks a known bug
(a pass is XPASS, an error); `/* vcc-xfail-host: ... */` the same for
--host only.  Exit status 1 on any failure.
A directory of src/test/cxx/abi (listed as cxx/NAME) is a C++ test
(doc/PLAN-cxx-sema.md C5.3): caller.cpp and callee.cpp, built by clang++ and
by vcc's C++ front end with bench/cxx-run.py's options; arm64 Linux, and
--target x86_64 for a test whose caller.cpp says `abi-cxx-x86_64`; skipped
for the other targets.  `/* abi-vflags: FLAGS */` in either half gives
vcc's build of that half extra flags (-fvir-cxx=only: the C++ front end's
direct VIR builder).
--host (macOS only): both halves built for the host (Apple arm64 ABI,
system headers), linked by clang and run natively.
--target wasm64 or wasm32: both halves built for wasm*-unknown-emscripten as
bench/vcc-wasm.py builds them (vcc's side by `vpp -c`, its own assembler and
object writer), linked by emcc (with --vlink: vlink as wasm-ld) and run under
node.  `/* vcc-xfail-wasm: ... */` marks a known bug there, `/* vcc-skip-wasm32:
reason */` a test that does not apply to ILP32.
--target x86_64 (an x86-64 Linux host): both halves built for x86_64-linux-gnu
as bench/vcc-x86.py builds them (vcc's side by `vpp -S` and clang's
assembler), linked against glibc and run natively; `/* vcc-xfail-x86: ... */`
marks a known bug there.
--target win64: both halves built for x86_64-w64-mingw32 as bench/vcc-win64.py
builds them (vcc's side by `vpp -S` and clang's assembler), linked by lld
against the MinGW sysroot and run under Wine; `/* vcc-xfail-win64: ... */`
marks a known bug there, `/* vcc-skip-win64: reason */` a test that does not
apply (an LP64 or System V assumption).  --vir: accepted, no effect
(VIR is vcc's only code generator).  The tests under src/test/abi/avx* run only with
--target x86_64 (a host with AVX2; avx512*: a host with AVX-512).  The tests under src/test/abi/msabi* also run natively on an
x86-64 Linux host (--target x86_64): ms_abi functions against clang.
"""
import importlib.util, os, re, shutil, sys, tempfile

B = os.path.dirname(os.path.abspath(__file__))
spec = importlib.util.spec_from_file_location('ct', f'{B}/vcc-ctests.py')
ct = importlib.util.module_from_spec(spec); spec.loader.exec_module(ct)
D = f'{ct.T}/abi'
DXX = f'{ct.T}/cxx/abi'	# the C++ tests, listed as cxx/NAME
CXXFL = ['-x', 'c++', '-std=c++20', '-fno-exceptions', '-fno-rtti']


HOST = False
WASM = None	# the vcc-wasm.py module, with its target set, for --target wasm64/wasm32
X86 = None	# the vcc-x86.py module, for --target x86_64
W64 = None	# the vcc-win64.py module, for --target win64
VLINK = False
VIRFL = []	# vcc's flags for its code generator (none: VIR is the only one)
HOSTFL = ['-O2', '-fno-stack-protector']


def host_has(feature):
    with open('/proc/cpuinfo') as f:
        return feature in f.read().split()


def compile_(cc, src, obj, inc):
    base = HOSTFL if HOST else WASM.BASE if WASM else X86.BASE if X86 else W64.BASE if W64 else ct.BASE
    text = open(src).read()
    flags, _ = ct.exec_marks(text)
    base = [*base, *flags]
    # `/* abi-vflags: F */`: flags for vcc's half alone, after --vflags so
    # that a test's own win
    vflags = VIRFL + [x for m in re.finditer(r'/\*\s*abi-vflags:(.*?)\*/', text) for x in m.group(1).split()]
    if src.endswith('.cpp'):
        base = [*base, *CXXFL]
    if (X86 or W64) and cc != 'clang':
        rc, _, err = ct.sh([ct.VPP, '-S'] + base + vflags + ['-I', inc, src, '-o', obj + '.s'])
        if not rc:
            rc, _, err = ct.sh([ct.CL, (X86 or W64).TGT, '-c', obj + '.s', '-o', obj])
        return rc, err.decode(errors='replace')
    if cc == 'clang':
        cmd = [ct.CL] + base + ct.CLFL + ['-I', inc, '-c', src, '-o', obj]
    else:
        cmd = [ct.VPP] + base + vflags + ['-I', inc, '-c', src, '-o', obj]
    rc, _, err = ct.sh(cmd)
    return rc, err.decode(errors='replace')


def one(name, wd, verbose):
    d, ext = f'{D}/{name}', '.c'
    if name.startswith('cxx/'):
        d, ext = f'{DXX}/{name[4:]}', '.cpp'
    src = open(f'{d}/caller{ext}').read()
    # (C++ also natively with --target x86_64 where the test says so)
    if ext == '.cpp' and (HOST or WASM or W64 or X86 and 'abi-cxx-x86_64' not in src):
        return 'skip', 'C++: arm64 Linux only', None
    contract = re.search(r'/\*\s*abi-targets:\s*linux;(.*?)\*/', src, re.S)
    if contract and (HOST or WASM):
        return 'skip', 'Linux-only ABI contract: ' + ' '.join(contract.group(1).split()), None
    if W64:
        sk = re.search(r'/\*\s*vcc-skip-win64:(.*?)\*/', src, re.S)
        if sk:
            return 'skip', ' '.join(sk.group(1).split()), None
        if name.startswith('avx'):
            return 'skip', 'AVX: the System V x86-64 target only', None
    elif not (X86 or W64 or WASM or HOST) and re.search(r'/\*\s*vcc-skip-arm64:', src):
        return 'skip', ' '.join(re.search(r'/\*\s*vcc-skip-arm64:(.*?)\*/', src, re.S).group(1).split()), None
    elif name.startswith('msabi') and not X86:
        return 'skip', 'ms_abi/sysv_abi: x86-64 only', None
    elif name.startswith('avx') and not X86:
        return 'skip', 'AVX: the System V x86-64 target only', None
    elif name.startswith('avx512') and not host_has('avx512bw'):
        return 'skip', 'this host has no AVX-512', None
    xf = re.search(r'/\*\s*vcc-xfail:(.*?)\*/', src, re.S) or (HOST and re.search(r'/\*\s*vcc-xfail-host:(.*?)\*/', src, re.S)) \
        or (WASM and re.search(r'/\*\s*vcc-xfail-wasm:(.*?)\*/', src, re.S)) \
        or (X86 and re.search(r'/\*\s*vcc-xfail-x86:(.*?)\*/', src, re.S)) \
        or (W64 and re.search(r'/\*\s*vcc-xfail-win64:(.*?)\*/', src, re.S))
    xf = ' '.join(xf.group(1).split()) if xf else None
    if WASM and 'wasm32' in WASM.TGT:
        sk = re.search(r'/\*\s*vcc-skip-wasm32:(.*?)\*/', src, re.S)
        if sk:
            return 'skip', ' '.join(sk.group(1).split()), None
    objs = {}
    for half in ('caller', 'callee'):
        for cc in ('clang', 'vcc'):
            o = f'{wd}/{half}.{cc}.o'
            rc, err = compile_(cc, f'{d}/{half}{ext}', o, d)
            if rc:
                return ('test' if cc == 'clang' else 'fail'), f'{cc} {half}{ext}: {ct.first_err(err)}', xf
            objs[half, cc] = o
    ref = None
    bad = []
    for a in ('clang', 'vcc'):
        for b in ('clang', 'vcc'):
            elf = f'{wd}/{a}-{b}.elf'
            if HOST:
                rc, _, err = ct.sh([ct.CL, objs['caller', a], objs['callee', b], '-o', elf])
                err = err.decode(errors='replace')
            elif WASM:
                elf = f'{wd}/{a}-{b}.js'
                rc, err = WASM.link([objs['caller', a], objs['callee', b]], elf, VLINK)
            elif X86:
                rc, err = X86.link([objs['caller', a], objs['callee', b]], elf)
            elif W64:
                elf = f'{wd}/{a}-{b}.exe'
                rc, err = W64.link([objs['caller', a], objs['callee', b]], elf)
            else:
                rc, err = ct.link([objs['caller', a], objs['callee', b]], elf)
            if rc:
                return 'fail', f'link {a}x{b}: {ct.first_err(err)}', xf
            if WASM:
                rc, out = WASM.run(elf)
            elif X86:
                rc, out = X86.run(elf)
            elif W64:
                rc, out, _ = W64.run(elf)
                if rc == 'timeout':	# (once more: Wine's first start in a fresh prefix is slow)
                    rc, out, _ = W64.run(elf)
            elif HOST:
                rc, out, _ = ct.sh([elf], timeout=20)
                out = out.decode('latin-1')
            else:
                rc, out = ct.qemu(elf)
            if (a, b) == ('clang', 'clang'):
                if rc != 0:
                    return 'test', f'clang x clang exits {rc}: {out.strip()[:200]}', xf
                ref = out
            elif rc != 0 or out != ref:
                bad.append(f'caller {a} x callee {b}: exit {rc}' + (f': {out.strip()[:300]}' if verbose or out != ref else ''))
    return ('fail' if bad else 'pass'), '; '.join(bad), xf


def main():
    global HOST
    av = sys.argv[1:]
    if '--generated' in av:
        av.remove('--generated')
        if '--target' in av:
            i = av.index('--target') + 1
            if i < len(av) and av[i] in ('x86_64', 'win64'):
                av[i] = 'x86_64-linux-gnu' if av[i] == 'x86_64' else 'x86_64-w64-mingw32'
        os.execv(sys.executable, [sys.executable, f'{B}/vcc-abi-generated.py', *av])
    verbose = '-v' in av
    while '--vflags' in av:	# flags for vcc's side alone (e.g. -fvir-cxx=on)
        i = av.index('--vflags')
        if i + 1 == len(av) or av[i + 1] in ('--host', '--target', '--vlink', '--vir', '--vflags'):
            sys.exit('vcc-abi: --vflags needs a value')
        VIRFL.extend(av[i + 1].split())
        del av[i:i + 2]
    HOST = '--host' in av
    av = [a for a in av if a not in ('-v', '--host')]
    global WASM, VLINK
    VLINK = '--vlink' in av
    av = [a for a in av if a != '--vlink']
    if '--target' in av:
        i = av.index('--target')
        t = av[i + 1]
        del av[i:i + 2]
        if t not in ('wasm64', 'wasm32', 'x86_64', 'win64'):
            sys.exit(f'vcc-abi: --target {t}: wasm64, wasm32, x86_64 or win64')
        if '--vir' in av:	# (VIR is the only code generator: accepted, no effect)
            av.remove('--vir')
        if t == 'win64':
            global W64
            spec = importlib.util.spec_from_file_location('vw64', f'{B}/vcc-win64.py')
            W64 = importlib.util.module_from_spec(spec); spec.loader.exec_module(W64)
            why = W64.hostenv.mingw_missing()
            if why:
                sys.exit(f'vcc-abi: {why}')
            W64.rt_obj()
            W64.hostenv.wine_start(W64.PREFIX)
        elif t == 'x86_64':
            global X86
            spec = importlib.util.spec_from_file_location('vx', f'{B}/vcc-x86.py')
            X86 = importlib.util.module_from_spec(spec); spec.loader.exec_module(X86)
            X86.rt_obj()
        else:
            spec = importlib.util.spec_from_file_location('vw', f'{B}/vcc-wasm.py')
            WASM = importlib.util.module_from_spec(spec); spec.loader.exec_module(WASM)
            WASM.set_target(t == 'wasm32')
            WASM.rt_obj()
            if VLINK:
                WASM.VLENV = WASM.vlink_env()
    pat = av[0] if av else None
    if not HOST and not WASM and not X86 and not W64:
        ct.build_rt()
    names = sorted(n for n in os.listdir(D) if os.path.isdir(f'{D}/{n}') and (not pat or re.search(pat, n)))
    if os.path.isdir(DXX):
        names += sorted(f'cxx/{n}' for n in os.listdir(DXX)
                        if os.path.isdir(f'{DXX}/{n}') and (not pat or re.search(pat, f'cxx/{n}')))
    tmp = tempfile.mkdtemp(prefix='vcc-abi-')
    fails = passes = xfails = skips = 0
    for n in names:
        wd = f'{tmp}/{n}'
        os.makedirs(wd)
        st, why, xf = one(n, wd, verbose)
        if st == 'skip':
            skips += 1
            print(f'skip  {n}: {why}', flush=True)
            continue
        if st == 'test':
            st = 'FAIL'; why = 'broken test: ' + why; fails += 1
        elif xf and st == 'fail':
            st = 'xfail'; why = f'{xf} [{why}]'; xfails += 1
        elif xf and st == 'pass':
            st = 'XPASS'; why = f'passes now: remove vcc-xfail ({xf})'; fails += 1
        elif st == 'fail':
            st = 'FAIL'; fails += 1
        else:
            passes += 1
        if st != 'pass' or verbose:
            print(f'{st:5} {n}: {why}', flush=True)
    shutil.rmtree(tmp, ignore_errors=True)
    print(f'abi{" (host)" if HOST else f" ({WASM.TGT[9:]})" if WASM else " (x86_64)" if X86 else " (win64)" if W64 else ""}: {passes} pass, {xfails} xfail, {fails} fail' + (f', {skips} skipped' if skips else ''))
    sys.exit(1 if fails else 0)


if __name__ == '__main__':
    main()

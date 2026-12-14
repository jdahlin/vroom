#!/usr/bin/env python3
"""vcc-driver.py: command lines -> what vpp must do, against clang (TODO.md T11).

  bench/vcc-driver.py [-v]

A row is (flags, probe).  The probe is preprocessed (-E -P) by clang and by
vpp with the same flags and the token streams must be equal.  Starts with
the predefines that follow from -O and from -march/-mcpu (LSE); add rows as driver items are fixed.
"""
import os, subprocess, sys, tempfile
import importlib.util
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
spec = importlib.util.spec_from_file_location('vd', os.path.join(os.path.dirname(os.path.abspath(__file__)), 'vcc-diff.py'))
vd = importlib.util.module_from_spec(spec); spec.loader.exec_module(vd)

OPT_PROBE = '''
#ifdef __OPTIMIZE__
optimize __OPTIMIZE__
#endif
#ifdef __OPTIMIZE_SIZE__
optimize_size __OPTIMIZE_SIZE__
#endif
#ifdef __NO_INLINE__
no_inline __NO_INLINE__
#endif
'''
LSE_PROBE = '''
#ifdef __ARM_FEATURE_ATOMICS
lse __ARM_FEATURE_ATOMICS
#endif
'''
TARGETS = ['--target=aarch64-linux-gnu', '--target=arm64-apple-darwin']
ROWS = [(t, f, OPT_PROBE) for t in TARGETS for f in
        ['', '-O0', '-O1', '-O2', '-O3', '-O', '-Os', '-Oz', '-Os -O2', '-O2 -O0', '-O0 -Oz', '-Og']]
ROWS += [(TARGETS[0], f, LSE_PROBE) for f in
         ['', '-march=armv8-a', '-march=armv8.1-a', '-march=armv8.5-a', '-march=armv9-a', '-march=armv8-a+lse',
          '-march=armv8.5-a+nolse', '-march=armv8.2-a+crypto+nolse+lse', '-mcpu=cortex-a53', '-mcpu=cortex-a76',
          '-mcpu=neoverse-n1', '-mcpu=cortex-a72+lse', '-mcpu=cortex-a76 -march=armv8-a',
          '-march=armv8-a -mcpu=cortex-a76', '-mcpu=apple-m1']]
ROWS += [(TARGETS[1], '', LSE_PROBE)]
# x86 instruction-set switches on arm64: errors, except -msse4/-msse4.2 (only unused in clang)
ROWS += [(t, f, LSE_PROBE) for t in TARGETS for f in
         ['-mavx2', '-msse -msse2', '-mno-avx', '-maes', '-mx87', '-msse4.2', '-msse4', '-mno-red-zone']]

def run(cmd, src):
    r = subprocess.run(cmd + [src], capture_output=True, text=True)
    return r.returncode, r.stdout, r.stderr

# -E with errors: clang still prints the text to stdout (status 1)
ERR_ROWS = [
    ('--target=aarch64-linux-gnu', '', 'int a;\n#error x\nint b;\n#include "nonexistent.h"\nint c;\n'),
]

# diagnostics options (PLAN-diag D1.3, D3): vcc's own, checked on what vcc prints
DIAG_SRC = 'int counter;\nint a = countr;\nint b = countr;\nint c = 1 +;\n'


def return_rows(d):
    """Default errors controlled by return-type/return-mismatch, including pragmas."""
    import re
    cases = [(flags, '') for flags in [
        '', '-w', '-Wno-error', '-Wno-error=return-type', '-Wno-error=return-mismatch',
        '-Wno-return-type', '-Wno-return-mismatch', '-Werror=return-mismatch',
        '-Wno-error=return-type -Werror', '-Wno-error=return-type -Werror=return-mismatch',
        '-Wno-return-type -Wreturn-type', '-w -Wno-error=return-type',
        '-w -Werror=return-type', '-Wno-error=return-mismatch -Werror=return-type',
    ]]
    cases += [('-Werror', '#pragma clang diagnostic ' + state + ' "-Wreturn-type"\n')
              for state in ('ignored', 'warning', 'error')]
    cases += [('', '#pragma clang diagnostic push\n#pragma clang diagnostic ignored "-Wreturn-mismatch"\n'
                   '#pragma clang diagnostic pop\n')]
    rows = []
    for target in ('x86_64-linux-gnu', 'aarch64-linux-gnu'):
        for i, (flags, pragma) in enumerate(cases):
            src = os.path.join(d, f'return-{target}-{i}.c')
            open(src, 'w').write(pragma + 'void f(void) { return 3; }\nint g(void) { return; }\n')
            def check(src=src, flags=flags, target=target):
                answers = []
                for compiler in (vd.CL, vd.VPP):
                    rc, _, err = run([compiler, '--target=' + target, '-fsyntax-only',
                                      '-fno-color-diagnostics'] + flags.split(), src)
                    answers.append((rc, re.findall(r': (error|warning):', err)))
                return answers[0] == answers[1]
            rows.append((f'return policy {target} {flags or "default"} {i}', check))
    for target in ('x86_64-linux-gnu', 'aarch64-linux-gnu'):
        for flags in ('', '-ferror-limit=1', '-ferror-limit=2', '-ferror-limit=0',
                      '-Wno-error=return-type', '-Werror=return-type -ferror-limit=1',
                      '-Wno-return-type -Wreturn-type -Werror -ferror-limit=1'):
            src = os.path.join(d, 'return-emit.c')
            open(src, 'w').write('void f(void) { return 1; }\nvoid g(void) { return 2; }\nvoid h(void) { return 3; }\n')
            def check_emit(target=target, flags=flags, src=src):
                answers = []
                for i, compiler in enumerate((vd.CL, vd.VPP)):
                    output = os.path.join(d, f'return-emit-{i}.s')
                    if os.path.exists(output): os.unlink(output)
                    rc, _, err = run([compiler, '--target=' + target, '-S', '-o', output,
                                      '-fno-color-diagnostics'] + flags.split(), src)
                    answers.append((rc, os.path.exists(output),
                                    re.findall(r': (?:fatal )?(error|warning):', err),
                                    'too many errors emitted' in err))
                return answers[0] == answers[1]
            rows.append((f'return emit/limit {target} {flags or "default"}', check_emit))
    for target in ('x86_64-linux-gnu', 'aarch64-linux-gnu'):
        for limit in (0, 1, 2):
            src = os.path.join(d, 'independent-errors.c')
            open(src, 'w').write('int a = ;\nint b = ;\nint c = ;\n')
            def check_errors(target=target, limit=limit, src=src):
                answers = []
                for compiler in (vd.CL, vd.VPP):
                    rc, _, err = run([compiler, '--target=' + target, '-fsyntax-only',
                                      '-fno-color-diagnostics', f'-ferror-limit={limit}'], src)
                    answers.append((rc, re.findall(r': (?:fatal )?(error|warning):', err),
                                    'too many errors emitted' in err))
                return answers[0] == answers[1]
            rows.append((f'independent error limit {target} {limit}', check_errors))
    return rows


def diag_rows(d):
    import json
    spec = importlib.util.spec_from_file_location('sc', os.path.join(os.path.dirname(os.path.abspath(__file__)), 'sarif-check.py'))
    sc = importlib.util.module_from_spec(spec); spec.loader.exec_module(sc)
    src = os.path.join(d, 'diag.c')
    open(src, 'w').write(DIAG_SRC)
    sf = os.path.join(d, 'out.sarif')

    ok_src = os.path.join(d, 'ok.c')
    open(ok_src, 'w').write('int ok;\n')

    def v(*fl, f=src, env=None):
        r = subprocess.run([vd.VPP, '--target=aarch64-linux-gnu', '-fsyntax-only', '-fno-color-diagnostics'] + list(fl) + [f],
                           capture_output=True, text=True, env=dict(os.environ, **(env or {})))
        return r.returncode, r.stderr

    def json_lines(err):
        recs = [json.loads(l) for l in err.splitlines()]
        return len(recs) == 3 and all(r['id'] and 'rendered' in r for r in recs)

    def sarif_ok(err):
        return not sc.check(json.loads(err)) and len(json.loads(err)['runs'][0]['results']) == 3

    return [
        ('-fdiagnostics-format=json', lambda: (lambda rc, e: rc == 1 and json_lines(e))(*v('-fdiagnostics-format=json'))),
        ('-fdiagnostics-format=sarif', lambda: (lambda rc, e: rc == 1 and sarif_ok(e))(*v('-fdiagnostics-format=sarif'))),
        ('-fdiagnostics-add-output=sarif:file=F', lambda: (lambda rc, e: rc == 1 and 'errors generated' in e
                                                          and sarif_ok(open(sf).read()))(*v(f'-fdiagnostics-add-output=sarif:file={sf}'))),
        ('-fdiagnostics-show-id', lambda: (lambda rc, e: e.count('[err_undeclared_var_use_suggest]') == 2
                                           and '[err_expected_expression]' in e)(*v('-fdiagnostics-show-id'))),
        ('-fspell-checking-limit=1', lambda: v('-fspell-checking-limit=1')[1].count('did you mean') == 1),
        ('-fno-spell-checking', lambda: v('-fno-spell-checking')[1].count('did you mean') == 0),
        # D4: the snippet styles; every header line stays clang's in all of them
        ('-fdiagnostics-style=vcc (default)', lambda: (lambda rc, e: rc == 1 and '| int a = countr;' in e
                                                      and 'the source line' not in e)(*v())),
        ('-fdiagnostics-style=clang', lambda: (lambda rc, e: rc == 1 and e.count('  |         ^') >= 1
                                               and 'note: ' in e)(*v('-fdiagnostics-style=clang'))),
        ('-fdiagnostics-style=narrated', lambda: (lambda rc, e: rc == 1 and 'the source line is: int a = countr;' in e
                                                  and ' | ' not in e)(*v('-fdiagnostics-style=narrated'))),
        ('-fdiagnostics-text-art-charset=unicode', lambda: '\u2502' in v('-fdiagnostics-text-art-charset=unicode')[1]),
        ('-fdiagnostics-text-art-charset=ascii', lambda: '\u2502' not in v('-fdiagnostics-text-art-charset=ascii')[1]),
        ('-fdiagnostics-style=bogus', lambda: (lambda rc, e: rc == 1 and "invalid value 'bogus'" in e)(
            *v('-fdiagnostics-style=bogus'))),
        ('same headers in every style', lambda: len({tuple(l for l in v(f'-fdiagnostics-style={s}')[1].splitlines()
                                                          if l.startswith(src)) for s in ('vcc', 'clang', 'narrated')}) == 1),
        # D2.1: a delayed bug in a TU without errors is an internal error; with errors it is silent
        ('delayed bug, no error', lambda: (lambda rc, e: rc == 1 and 'internal error' in e)(
            *v(f=ok_src, env={'VCC_TEST_DELAYED_BUG': '1'}))),
        ('delayed bug after an error', lambda: (lambda rc, e: rc == 1 and 'internal error' not in e)(
            *v(env={'VCC_TEST_DELAYED_BUG': '1'}))),
        # R2: an internal error ends the job with status 70, the place and the TU in the message, no signal
        ('internal error: status 70 and its place', lambda: (lambda rc, e: rc == 70 and 'internal error: ' in e
                                                              and 'translation-unit.cpp:' in e and 'bug in vcc' in e)(
            *v(f=ok_src, env={'VCC_TEST_VBUG': '1'}))),
    ]

# -E without -P: line markers byte for byte (files in the temporary directory, run there)
MARK_FILES = {
    'a.h': 'int a;\n',
    'sys/b.h': '#pragma once\nint b;\n#include "c.h"\n',
    'sys/c.h': 'int c;\n',
    'im.h': '#ifndef IMG\n#define IMG\n#include "a.h"\n#define IM 42\nint junk;\n#endif\n',
}
MARK_PROBE = ('#include "a.h"\nint x;\n' + '\n' * 10 + 'int y;\n#include <b.h>\n#include <b.h>\n'
              '#pragma clang assume_nonnull begin\n' + '\n' * 12 + '#pragma clang assume_nonnull end\n'
              '#line 100 "other.c"\nint z;\n#line 7\nint w;\n# 30 "m\\"q.c"\nint v;\n')
MARK_ROWS = [(t, f) for t in TARGETS for f in
             ['', '-undef', '-include a.h -DQ=2 -UQ', '-include sys/b.h -include ./a.h', '-std=c23',
              '-ffreestanding -std=c89', '-x assembler-with-cpp', '-mgeneral-regs-only -fshort-wchar -fPIC',
              '-fno-PIE -fno-asynchronous-unwind-tables', '-imacros im.h', '-include a.h -imacros im.h -imacros im.h',
              '-std=iso9899:199409', '-std=c2y', '-std=gnu1x', '-fsigned-char', '-funsigned-char',
              '-fno-unsigned-char -fno-signed-char', '-ffast-math', '-ffast-math -fmath-errno -pthread',
              '-ffast-math -fno-finite-math-only', '-fno-math-errno -ffinite-math-only', '-fmath-errno']]
MARK_ROWS += [('--target=arm64-apple-macos' + v, f) for v, f in
              [('', '-mmacosx-version-min=13.0'), ('14', ''), ('15.2', ''), ('10.15', ''), ('10.9', ''),
               ('11', '-mmacosx-version-min=12.3.1')]]
# Windows x64 (MinGW-w64, PLAN-win64.md WIN1): the same flags, the triple's spellings and its own switches
WIN64 = '--target=x86_64-w64-mingw32'
MARK_ROWS += [(WIN64, f) for f in
              ['', '-undef', '-include a.h -DQ=2 -UQ', '-std=c23', '-std=c89', '-ansi', '-std=gnu99', '-ffreestanding -std=c89',
               '-x assembler-with-cpp', '-mgeneral-regs-only -fshort-wchar -fPIC', '-fno-PIE -fno-asynchronous-unwind-tables',
               '-fpie', '-fno-pic', '-fasynchronous-unwind-tables', '-imacros im.h', '-funsigned-char', '-fsigned-char',
               '-ffast-math', '-ffast-math -fmath-errno -pthread', '-pthread', '-municode', '-municode -DUNICODE=2 -DX',
               '-mms-bitfields', '-mno-ms-bitfields', '-march=haswell', '-march=znver4 -mno-avx512f', '-mavx2 -mno-sse4.2',
               '-mno-sse2', '-O0', '-O2', '-Os', '-Og']]
MARK_ROWS += [(t, f) for t in ('--target=x86_64-pc-windows-gnu', '--target=x86_64-w64-windows-gnu') for f in ['', '-std=c23', '-municode']]

def mark_rows(verbose):
    bad = 0
    with tempfile.TemporaryDirectory() as d:
        for name, text in MARK_FILES.items():
            os.makedirs(os.path.join(d, os.path.dirname(name)), exist_ok=True)
            open(os.path.join(d, name), 'w').write(text)
        open(os.path.join(d, 'm.c'), 'w').write(MARK_PROBE)
        for t, flags in MARK_ROWS:
            for mode in (['-E'], ['-E', '-dM']):
                fl = [t, '-isystem', 'sys'] + flags.split() + mode + ['m.c']
                r = [subprocess.run([x] + fl, cwd=d, capture_output=True) for x in (vd.CL, vd.VPP)]
                ok = r[0].returncode == r[1].returncode and r[0].stdout == r[1].stdout
                if not ok:
                    bad += 1
                if verbose or not ok:
                    print(f'{"ok  " if ok else "FAIL"} {" ".join(mode)} {t} {flags or "(none)"}')
                    if not ok:
                        import difflib
                        for l in list(difflib.unified_diff(r[0].stdout.decode().splitlines(), r[1].stdout.decode().splitlines(),
                                                           'clang', 'vpp', n=0, lineterm=''))[:10]:
                            print('  ' + l)
    return bad

# Windows x64 links (PLAN-win64.md WIN5/WIN6): vcc -v's vlink line against the ld.lld line of clang -###
# for the same command line, with compiler-rt's builtins as libvccrt.a (clang's resource -L dropped)
LINK_ROWS = ['', '-static', '-shared', '-municode', '-mwindows', '-mconsole', '-mthreads', '-pthread', '-s',
             '-mwindows -municode', '-static -mthreads -pthread', '-nostdlib', '-nodefaultlibs', '-nostartfiles',
             '-fstack-protector', '-fstack-protector-strong', '-fstack-protector-all -static',
             '-fstack-protector-strong -fno-stack-protector', '-fstack-protector -mthreads', '-g', '-g -s',
             '-ffunction-sections -fdata-sections -Wl,--gc-sections', '-fPIC', '-fno-asynchronous-unwind-tables',
             '-L/x -lfoo -Wl,--major-os-version,6', '-Xlinker --strip-debug', '-shared -Wl,--out-implib,libt.dll.a']

def link_rows(verbose):
    import winehelp, re, shlex
    S = winehelp.MINGW_SYSROOT
    if winehelp.mingw_missing():
        print('skip link rows (no MinGW sysroot)')
        return 0, 0
    res = winehelp.mingw_resource_dir()
    bad = 0
    def norm(toks):
        out = []
        for t in toks:
            t = t.replace(S, 'S')
            if t == f'-L{res.replace(S, "S")}/lib/windows':
                continue
            if t.endswith('/ld.lld') or t == 'vlink':
                t = 'LD'
            elif t.endswith('libclang_rt.builtins-x86_64.a') or t.endswith('/libvccrt.a'):
                t = 'RT'
            elif re.search(r'(/tmp/.*-[0-9a-zA-Z]+\.o|\.vcc-\d+\.o)$', t):
                t = 'OBJ'
            out.append(t)
        return out
    with tempfile.TemporaryDirectory() as d:
        open(f'{d}/l.c', 'w').write('int main(void) { return 0; }\n')
        for flags in LINK_ROWS:
            fl = ['--target=x86_64-w64-mingw32', f'--sysroot={S}'] + flags.split() + ['l.c', '-o', 'l.exe']
            c = subprocess.run([vd.CL, f'-resource-dir={res}', '-rtlib=compiler-rt', '--unwindlib=none', '-fuse-ld=lld', '-###'] + fl,
                               cwd=d, capture_output=True, text=True)
            ld = [l for l in c.stderr.splitlines() if 'ld.lld' in l]
            v = subprocess.run([vd.VPP, '-v'] + fl, cwd=d, capture_output=True, text=True)
            vl = [l for l in v.stderr.splitlines() if l.startswith('vlink ')]
            a = norm(shlex.split(ld[-1])) if ld else ['(no ld.lld line)']
            b = norm(vl[-1].split()) if vl else ['(no vlink line: ' + v.stderr.strip()[-120:] + ')']
            ok = a == b
            bad += not ok
            if verbose or not ok:
                print(f'{"ok  " if ok else "FAIL"} link {flags or "(none)"}' + ('' if ok else f'\n  clang: {" ".join(a)}\n  vcc:   {" ".join(b)}'))
    return bad, len(LINK_ROWS)

# Windows x64 code-generation flags (WIN6), each against clang -S of one probe: what the flag changes
CG_SRC = ('#include <string.h>\nint d1 = 1;\nint b1;\nconst int r1 = 3;\nstatic int s1 = 4;\n__thread int t1 = 5;\n'
          'void use(char *);\nint f(int x) { char b[32]; use(b); return x + d1 + b1 + r1 + s1 + t1; }\n'
          'static int g(int x) { return x * 2; }\nint h(int x) { return g(x) + f(x); }\n')

def cg_feature(text, what):
    import re
    if what == 'sections':	# the function and data sections, clang's ,unique,N aside
        return sorted(re.sub(r',unique,\d+', '', l.strip()) for l in text.splitlines()
                      if l.strip().startswith('.section') and not re.search(r'debug|drectve|refptr', l))
    if what == 'seh':		# unwind tables: any .seh_ directive (.pdata/.xdata from them)
        return any('.seh_' in l for l in text.splitlines())
    if what == 'ssp':		# the guard and the failure call
        return ('.refptr.__stack_chk_guard' in text, '__stack_chk_fail' in text)
    return text

CG_ROWS = [('-ffunction-sections', 'sections'), ('-fdata-sections', 'sections'), ('-ffunction-sections -fdata-sections', 'sections'),
           ('', 'seh'), ('-fno-asynchronous-unwind-tables', 'seh'), ('-funwind-tables', 'seh'),
           ('-fno-asynchronous-unwind-tables -funwind-tables', 'seh'), ('-funwind-tables -fno-asynchronous-unwind-tables', 'seh'),
           ('-fno-unwind-tables', 'seh'), ('-fno-asynchronous-unwind-tables -fasynchronous-unwind-tables', 'seh'),
           ('-fno-asynchronous-unwind-tables -fno-unwind-tables', 'seh'),
           ('-fstack-protector', 'ssp'), ('-fstack-protector-strong', 'ssp'), ('-fstack-protector-all', 'ssp'), ('', 'ssp')]
PIC_FLAGS = ['-fPIC', '-fpic', '-fPIE', '-fpie', '-fno-pic', '-fno-PIE', '-fno-pie', '-fPIC -fno-pic']

def codegen_rows(verbose):
    import winehelp
    if winehelp.mingw_missing():
        print('skip codegen rows (no MinGW sysroot)')
        return 0, 0
    bad = n = 0
    with tempfile.TemporaryDirectory() as d:
        open(f'{d}/g.c', 'w').write(CG_SRC)
        def S(cc, flags):
            # the sysroot for <stddef.h>: vcc's own Windows headers leave it to MinGW-w64 (WIN8)
            r = subprocess.run([cc, '--target=x86_64-w64-mingw32', f'--sysroot={winehelp.MINGW_SYSROOT}', '-O0', '-S', '-o', '-',
                                '-isystem', f'{vd.R}/src/test/rt/include']
                               + flags.split() + ['g.c'], cwd=d, capture_output=True, text=True)
            return r.stdout if not r.returncode else 'error: ' + r.stderr
        for flags, what in CG_ROWS:
            a, b = cg_feature(S(vd.CL, flags), what), cg_feature(S(vd.VPP, flags), what)
            ok = a == b
            n += 1; bad += not ok
            if verbose or not ok:
                print(f'{"ok  " if ok else "FAIL"} codegen {what} {flags or "(none)"}' + ('' if ok else f'\n  clang: {a}\n  vcc:   {b}'))
        # -fPIC/-fPIE/-fno-pic: no effect on Windows' code (clang's -S is the same too)
        for cc in (vd.CL, vd.VPP):
            base = S(cc, '')
            for flags in PIC_FLAGS:
                ok = S(cc, flags) == base and not base.startswith('error')
                n += 1; bad += not ok
                if verbose or not ok:
                    print(f'{"ok  " if ok else "FAIL"} codegen {os.path.basename(cc)} {flags}: -S unchanged')
    return bad, n

def darwin_cxx_rows(d):
    """C++ on a Darwin host: <cstdarg> is the SDK's libc++ (usr/include/c++/v1), as Apple's clang++'s
    (the SDKs may differ: compared from the .sdk on)"""
    if sys.platform != 'darwin':
        return []
    src = os.path.join(d, 'libcxx.cpp')
    open(src, 'w').write('#include <cstdarg>\n')
    def header(cc):
        r = subprocess.run([cc, '-x', 'c++', '-M', src], capture_output=True, text=True)
        for w in r.stdout.split():
            if w.endswith('/cstdarg'):
                return w[w.find('.sdk/'):]
        return 'not found: ' + r.stderr.strip()
    return [('darwin c++: <cstdarg> from the SDK\'s libc++',
             lambda: header('/usr/bin/clang++') == header(vd.VPP) == '.sdk/usr/include/c++/v1/cstdarg')]

def native_triple_rows(d):
    """--target= naming the host's own triple keeps the system headers (x86-64 hosts)"""
    import platform
    if platform.system() != 'Linux' or platform.machine() != 'x86_64':
        return []
    src = os.path.join(d, 'native.c')
    open(src, 'w').write('#include <stdint.h>\nuint32_t x;\n')

    def check(target):
        answers = [run([c, '--target=' + target, '-fsyntax-only'], src)[0]
                   for c in (vd.CL, vd.VPP)]
        return answers == [0, 0]
    return [(f'system headers with --target={t}', lambda t=t: check(t))
            for t in ('x86_64-linux-gnu', 'x86_64-unknown-linux-gnu',
                      'x86_64-pc-linux-gnu')]


def target_spelling_rows(d):
    """Both target spellings select the same target or reject it."""
    src = os.path.join(d, 'target.c')
    open(src, 'w').write('__SIZEOF_LONG__ __SIZEOF_POINTER__\n')

    def compare(triple):
        options = (['--target=' + triple], ['-target', triple])
        results = [run([vd.VPP, '-E', '-P'] + option, src) for option in options]
        return results[0] == results[1] and results[0][0] == 0

    def reject(triple):
        options = (['--target=' + triple], ['-target', triple])
        flags = ['-c', '-o', os.devnull] if 'msvc' in triple else ['-fsyntax-only']
        results = [run([vd.VPP] + flags + option, src) for option in options]
        return all(rc != 0 and triple in err for rc, _, err in results)

    return ([('target spelling ' + t, lambda t=t: compare(t)) for t in
             ('aarch64-linux-gnu', 'x86_64-w64-mingw32')] +
            [('reject target spelling ' + t, lambda t=t: reject(t)) for t in
             ('x86_64-pc-windows-msvc', 'wasm32-unknown-unknown')])


def main():
    verbose = '-v' in sys.argv
    bad = 0
    with tempfile.TemporaryDirectory() as d:
        drows = (diag_rows(d) + return_rows(d) + darwin_cxx_rows(d) +
                 native_triple_rows(d) + target_spelling_rows(d))
        for name, fn in drows:
            ok = fn()
            bad += not ok
            if verbose or not ok:
                print(f'{"ok  " if ok else "FAIL"} {name}')
        for i, (t, flags, probe) in enumerate(ROWS + ERR_ROWS):
            src = os.path.join(d, f'p{i}.c')
            open(src, 'w').write(probe)
            fl = [t] + flags.split()
            rc, out, err = run([vd.CL, '-E', '-P'] + fl, src)
            vrc, vout, verr = run([vd.VPP, '-E', '-P'] + fl, src)
            ok = rc == vrc and (out.split() == vout.split() or
                              (i >= len(ROWS) and ''.join(out.split()) == ''.join(vout.split())))
            if not ok:
                bad += 1
            if verbose or not ok:
                print(f'{"ok  " if ok else "FAIL"} {t} {flags or "(none)"}' +
                      ('' if ok else f'\n  clang: {" ".join(out.split())}\n  vpp:   {" ".join(vout.split())} {verr.strip()}'))
    bad += mark_rows(verbose)
    lbad, nlink = link_rows(verbose)
    cbad, ncg = codegen_rows(verbose)
    bad += lbad + cbad
    n = len(ROWS) + len(ERR_ROWS) + len(drows) + 2 * len(MARK_ROWS) + nlink + ncg
    print(f'vcc-driver: {n - bad}/{n} ok')
    sys.exit(1 if bad else 0)

main()

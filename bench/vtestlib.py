"""vtestlib.py: how a harness runs many tests that compile a program and run it.

Every harness that builds a C (or later C++) program per test and runs it on this
x86-64 Linux host goes through vtest (src/bin/vtest/vtest.cpp), two processes
for all of its tests, not a process per compile, link and run:

    cases = [vtestlib.Case('name', cwd, ['--target=x86_64-linux-gnu', '-O2', 'a.c'])]
    built = vtestlib.build(cases, wd, vtest, jobs=6, link=vtestlib.link_arguments(rt_object))
    ran = vtestlib.run(wd, vtest, [i for i, b in built.items() if b.status in vtestlib.RUNNABLE])
    ran['name'].status, ran['name'].code, vtestlib.output(wd, 'name')

`vtest build` compiles each case with vcc's driver and links it with vlink in
one process; `vtest run` loads the images one after the other and runs them
(thread-local storage programs as a process each).  A case with more than one
source gives one argument list per source.  Statuses: see src/bin/vtest/vtest.cpp.
New tests that run a program on this host use it; arm64, qemu and Windows
targets will get the same on hosts of their own (TODO.md T-vtest-more).
"""
import os, subprocess, sys

RUNNABLE = ('built', 'native')


class Case:
    def __init__(self, ident, cwd, *sources):
        """sources: one compiler argument list (flags and the source file) per source"""
        self.ident, self.cwd, self.sources = ident, cwd, sources


class Result:
    def __init__(self, status, code, milliseconds):
        self.status, self.code, self.milliseconds = status, int(code), float(milliseconds)


def _print_file_name(compiler, name):
    return subprocess.run([compiler, f'-print-file-name={name}'], capture_output=True, text=True).stdout.strip()


def link_arguments(rt_object=None, libgcc=None, compiler='gcc'):
    """vtest build's link inputs: the test runtime object, libgcc, the unwinder (libgcc_s), libm and libc,
    and the C runtime files programs for the system's loader (thread-local
    storage) are linked with"""
    libs = [_print_file_name(compiler, n) for n in ('libgcc_s.so.1', 'libm.so.6', 'libc.so.6')]
    if libgcc is None:
        libgcc = subprocess.run([compiler, '-print-libgcc-file-name'], capture_output=True, text=True).stdout.strip()
    inputs = ([rt_object] if rt_object else []) + ([libgcc] if libgcc else []) + libs
    args = [x for f in inputs for x in ('--link', f)]
    args += [x for n in ('crt1.o', 'crti.o', 'crtbegin.o') for x in ('--exe-pre', _print_file_name(compiler, n))]
    args += [x for n in ('libc_nonshared.a', 'crtend.o', 'crtn.o') for x in ('--exe-post', _print_file_name(compiler, n))]
    return args


def write_manifest(cases, path):
    with open(path, 'w') as m:
        for c in cases:
            fields = [c.ident, c.cwd]
            for k, argv in enumerate(c.sources):
                fields += (['--and'] if k else []) + list(argv)
            m.write('\x1f'.join(fields) + '\n')


def _table(path):
    out = {}
    for line in open(path):
        i, st, code, ms = line.rstrip('\n').split('\t')
        out[i] = Result(st, code, ms)
    return out


def build(cases, wd, vtest, jobs=6, pie=False, link=(), timeout=None):
    """compile and link every case into wd/o; {ident: Result}, the milliseconds of each;
    timeout: seconds for the whole build (None: no limit)"""
    os.makedirs(wd, exist_ok=True)
    write_manifest(cases, f'{wd}/manifest')
    cmd = [vtest, 'build', f'{wd}/manifest', '-d', f'{wd}/o', '-j', str(jobs)] + (['--pie'] if pie else []) + list(link)
    try:
        r = subprocess.run(cmd, timeout=timeout)
    except subprocess.TimeoutExpired:
        sys.exit(f'vtestlib: vtest build timed out after {timeout}s')
    if r.returncode:
        sys.exit(f'vtestlib: vtest build failed (exit {r.returncode})')
    return _table(f'{wd}/o/build.tsv')


def run(wd, vtest, idents, timeout_ms=20000):
    """run the built cases named; {ident: Result} (status ok, signal, timeout or load)"""
    if not idents:
        return {}
    cmd = [vtest, 'run', '-d', f'{wd}/o', '--timeout', str(timeout_ms)]
    r = subprocess.run(cmd + list(idents))
    while r.returncode == 3:	# (a test closed or reopened stdout: vtest run saved its results, go on)
        r = subprocess.run(cmd + ['--resume'] + list(idents))
    if r.returncode:
        sys.exit(f'vtestlib: vtest run failed (exit {r.returncode}); one test: gdb --args {vtest} run -d {wd}/o ID')
    return _table(f'{wd}/o/results-named.tsv')


def output(wd, ident):
    """what the program wrote to stdout"""
    return open(f'{wd}/o/{ident}.out', 'rb').read()


def program_error(wd, ident):
    """what the program wrote to stderr; for a program that did not load (no .runerr), the loader's message"""
    path = f'{wd}/o/{ident}.runerr'
    if not os.path.exists(path):
        path = f'{wd}/o/{ident}.err'
    return open(path, errors='replace').read()


def build_error(wd, ident):
    """the compiler's and the linker's messages"""
    return open(f'{wd}/o/{ident}.err', errors='replace').read()


def object_path(wd, ident):
    return f'{wd}/o/{ident}.o'

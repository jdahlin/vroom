#!/usr/bin/env python3
"""ctests_lib.py: what the arm64 bare-metal helper scripts share (flags, tests() discovery, qemu, link, runtime build).
The suite runner that was here is `vtest suite` (doc/PLAN-tests.md T6/T9)."""
import difflib, hashlib, json, os, re, shutil, subprocess, sys, time
from collections import Counter, defaultdict
from multiprocessing import Pool
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
LINUX = sys.platform == 'linux'
BUILD = os.environ.get('VCC_BUILD') or os.path.join(os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))), 'build', 'linux/src' if LINUX else 'src')
LLVM_BIN = os.environ.get('LLVM', '/usr') + '/bin'

R = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
T = f'{R}/src/test'
RT = f'{T}/rt'
CL = LLVM_BIN + '/clang'
VXX = os.path.join(os.environ.get('VCC_BIN') or BUILD, 'v++')
OBJCOPY = LLVM_BIN + '/llvm-objcopy'
LLD = os.environ.get('VCC_LD') or shutil.which('ld.lld') or LLVM_BIN + '/ld.lld'	# VCC_LD=build/src/vlink: link with vlink
QEMU = shutil.which('qemu-system-aarch64') or '/opt/homebrew/bin/qemu-system-aarch64'
OUT = f'{BUILD}/ctests'
RES = subprocess.run([CL, '-print-resource-dir'], capture_output=True, text=True).stdout.strip() + '/include'

BASE = ['--target=aarch64-linux-gnu', '-nostdinc', '-I', f'{RT}/include', '-isystem', RES,
        '-fno-PIE', '-fno-asynchronous-unwind-tables', '-fno-stack-protector', '-O2',
        '-mno-outline-atomics']	# a Linux clang that finds libgcc calls __aarch64_ldadd4_acq_rel ..., which rt lacks
BASE += os.environ.get('VCC_CFLAGS', '').split()	# e.g. -fasynchronous-unwind-tables (both compilers)
# clang -O2, with gcc's leniency for old code (the tests are compiled by gcc -w)
CLFL = ['-w', '-Wno-error=implicit-function-declaration', '-Wno-error=implicit-int',
        '-Wno-error=int-conversion', '-Wno-error=incompatible-pointer-types', '-Wno-error=return-type',
        '-Wno-error=incompatible-function-pointer-types', '-fno-strict-aliasing', '-ffp-contract=off']
RTFL = ['--target=aarch64-linux-gnu', '-ffreestanding', '-fno-builtin', '-nostdinc', '-isystem', RES,
        '-fno-PIE', '-fno-asynchronous-unwind-tables', '-fno-stack-protector', '-O1']

# tcc tests2 that test tcc itself (see tcc-tests2/Makefile): run modes, -dt
# snippets, bounds checker, other targets, threads/TLS, several files, argv
# gcc torture tests whose output depends on the compiler, not on correctness
GCC_SKIP = {'return-addr': 'prints code addresses'}
# inline suite: tests whose result depends on the compiler, not on correctness
INLINE_SKIP = {
    'gcc/gcc.dg-ipa-ipa-sra-1': 'prints an int with %f and stack addresses',
    'gcc/gcc.dg-torture-matrix-6': 'reads a dead local through a pointer (*vel[1] = &d)',
    'gcc/gcc.dg-ipa-ipa-pta-19': 'ifunc: rt applies no IRELATIVE (clang -O2 folds the resolver)',
}
# inline suite: known vcc gaps (TODO.md), counted as xfail; a pass is an XPASS error
INLINE_XFAIL = {
    'gcc/gcc.dg-ipa-pr92497-1': 'TODO.md "IPA constant propagation": __builtin_constant_p of a noinline static function\'s constant argument',
}

TCC_SKIP = {
    '31_args': 'argv', '137_funcall_struct_args': 'void main: exit status undefined', '79_vla_continue': 'compares addresses of dead VLAs (clang and tcc differ)', '46_grep': 'argv, files', '34_array_assignment': 'not C (tcc skips it)',
    '60_errors_and_warnings': 'tcc -dt', '96_nodata_wanted': 'tcc -dt', '125_atomic_misc': 'tcc -dt',
    '128_run_atexit': 'tcc -dt', '139_arm64_errors': 'tcc -dt', '112_backtrace': 'tcc -b',
    '113_btdll': 'dll', '114_bound_signal': 'tcc -b', '115_bound_setjmp': 'tcc -b',
    '116_bound_setjmp2': 'tcc -b', '117_builtins': 'tcc -b', '126_bound_global': 'tcc -b',
    '132_bound_test': 'tcc -b', '98_al_ax_extend': 'i386', '99_fastcall': 'i386',
    '85_asm-outside-function': 'x86 asm', '127_asm_goto': 'x86 asm', '141_riscv_asm': 'riscv',
    '145_winarm64_interlocked': 'win32', '148_linker_symbols': 'shared libs',
    '106_versym': 'pthread', '124_atomic_counter': 'pthread', '144_tls': 'TLS', '146_tls_extern': 'TLS',
    '104_inline': 'two files', '120_alias': 'two files', '95_bitfields_ms': 'msvc layout',
}

def tests(suite, pat):
    ts = []
    if suite in (None, 'gcc'):
        d = f'{T}/gcc-torture/execute'
        ts += [('gcc', f[:-2], f'{d}/{f}') for f in sorted(os.listdir(d)) if f.endswith('.c')]
    if suite in (None, 'tcc'):
        d = f'{T}/tcc-tests2'
        ts += [('tcc', f[:-2], f'{d}/{f}') for f in sorted(os.listdir(d))
               if re.match(r'\d+_.*\.c$', f) and '+' not in f]
    if suite in (None, 'inline'):
        for sub in ('gcc', 'llvm'):
            d = f'{T}/inline/{sub}'
            ts += [('inline', f'{sub}/{f[:-2]}', f'{d}/{f}') for f in sorted(os.listdir(d)) if f.endswith('.c')]
    if suite in (None, 'alias'):	# GCC's strict-aliasing run tests (gcc.dg, gcc.dg/torture)
        d = f'{T}/alias/gcc'
        ts += [('alias', f'gcc/{f[:-2]}', f'{d}/{f}') for f in sorted(os.listdir(d)) if f.endswith('.c')]
    if suite in (None, 'vcc'):
        d = f'{T}/vcc'
        ts += [('vcc', f[:-2], f'{d}/{f}') for f in sorted(os.listdir(d)) if f.endswith('.c')]
    if pat:
        ts = [t for t in ts if re.search(pat, f'{t[0]}/{t[1]}')]
    return ts

DG = re.compile(r'\{\s*(dg-options|dg-additional-options)\s+(?P<brace>\{\s*)?"(?P<flags>[^"]*)"\s*(?(brace)\}\s*)(?P<selector>\{[^}]*\})?\s*\}')
def dg_flags(src):
    """options from dg-options/dg-additional-options that apply to aarch64-linux"""
    fl = []
    for m in DG.finditer(src):
        sel = m.group("selector")
        if sel and not re.search(r'aarch64|\*-\*-\*|lp64|int128|!', sel):
            continue
        fl += [x for x in m.group("flags").split() if not x.startswith(('-m', '-fno-tree', '-ftree', '-fdump'))]
    return fl

# the inline suite's dg options: gcc's pass switches (-fipa-pta, -fno-early-inlining, ...)
# only steer gcc; what clang also understands is kept, the rest dropped
INLINE_FLAGS = re.compile(r'-O\S*$|-[DU]\S+$|-std=\S+$|-w$|-W\S*$|-f(no-)?(inline|inline-functions|'
                          r'inline-small-functions|strict-aliasing|wrapv|builtin|gnu89-inline|common|'
                          r'unroll-loops|omit-frame-pointer|signed-char|unsigned-char)$')
TMO_SCALE = int(os.environ.get('VCC_TIMEOUT_SCALE', '1'))


def sh(cmd, timeout=60, **kw):
    try:
        p = subprocess.run(cmd, capture_output=True, timeout=timeout, **kw)
        return p.returncode, p.stdout, p.stderr
    except subprocess.TimeoutExpired as e:
        return 'timeout', e.stdout or b'', e.stderr or b''
    except OSError as e:
        return 'tool-error', b'', str(e).encode()


def reference_timeout(path):
    """Only explicitly marked heavy references get more than 60 seconds."""
    with open(path, errors='replace') as source:
        src = source.read()
    m = re.search(r'/\*\s*vcc-ref-timeout:\s*(\d+)\s*\*/', src)
    seconds = int(m.group(1)) if m else 60
    if not 1 <= seconds <= 600:
        raise ValueError('vcc-ref-timeout must be between 1 and 600 seconds')
    return seconds


def oracle_error(rc, err, stage, seconds):
    """Infrastructure failures must never become unsupported-source skips."""
    if isinstance(err, bytes):
        err = err.decode(errors='replace')
    reason = None
    if rc == 'timeout':
        reason = f'timed out after {seconds}s'
    elif rc == 'tool-error':
        reason = 'could not execute tool'
    elif isinstance(rc, int) and rc < 0:
        reason = f'terminated by signal {-rc}'
    elif rc and re.search(r'PLEASE submit a bug report|frontend command failed|unable to execute command', err):
        reason = f'tool failure (exit {rc})'
    elif rc and stage in ('link', 'assemble') and not err.strip():
        reason = f'tool failure (exit {rc}, no diagnostic)'
    elif rc and stage == 'compile' and 'error:' not in err:
        reason = f'tool failure (exit {rc}, no compiler diagnostic)'
    if reason:
        detail = first_err(err) if err.strip() else ''
        return {'error': 'oracle-' + stage,
                'why': f'{stage}: {reason}' + (': ' + detail if detail else '')}
    return None

def qemu(elf, cpu='max', diagnostics=False):
    rc, out, err = sh([QEMU, '-M', 'virt', '-cpu', cpu, '-m', '256M', '-nographic',
                       '-monitor', 'none', '-nic', 'none', '-semihosting', '-kernel', elf], timeout=20,
                      stdin=subprocess.DEVNULL)
    result = (rc, out.decode('latin-1').replace('\r\n', '\n'))
    return (*result, err) if diagnostics else result

VLINK = os.path.join(os.environ.get('VCC_BIN') or BUILD, 'vlink')
def link(objs, elf):
    args = ['-T', f'{RT}/link.ld', f'{OUT}/rt/start.o', f'{OUT}/rt/rt.o'] + objs
    rc, _, err = sh([LLD] + args + ['-o', elf])
    if not rc and os.environ.get('VCC_LDCMP'):
        # VCC_LDCMP=1: vlink must give lld's loaded image byte for byte
        rc2, _, err2 = sh([VLINK] + args + ['-o', elf + '.v'])
        if rc2:
            return rc2, 'error: vlink: ' + err2.decode(errors='replace')
        oc = LLVM_BIN + '/llvm-objcopy'
        sh([oc, '-O', 'binary', elf, elf + '.lb']); sh([oc, '-O', 'binary', elf + '.v', elf + '.vb'])
        if open(elf + '.lb', 'rb').read() != open(elf + '.vb', 'rb').read():
            return 1, 'error: vlink image differs from lld'
        # and the program headers (PT_LOAD split, PT_TLS, PT_GNU_RELRO, ...)
        rd = LLVM_BIN + '/llvm-readelf'
        ph = [[l.split() for l in subprocess.run([rd, '-lW', e], capture_output=True, text=True).stdout.splitlines()
               if l.strip()[:4] in ('LOAD', 'TLS ', 'GNU_', 'PHDR', 'NOTE')] for e in (elf, elf + '.v')]
        if ph[0] != ph[1]:
            return 1, 'error: vlink program headers differ from lld'
    return rc, err.decode(errors='replace')

def first_err(s):
    for l in s.splitlines():
        if 'error' in l:
            return re.sub(r'^.*?error: ', '', l).strip()
    return s.strip().splitlines()[0] if s.strip() else '(no message)'

def build_rt():
    os.makedirs(f'{OUT}/rt', exist_ok=True)
    for src, o in (('rt.c', 'rt.o'), ('start.S', 'start.o')):
        if not os.path.exists(f'{OUT}/rt/{o}') or os.path.getmtime(f'{OUT}/rt/{o}') < os.path.getmtime(f'{RT}/{src}'):
            subprocess.run([CL] + RTFL + ['-c', f'{RT}/{src}', '-o', f'{OUT}/rt/{o}'], check=True)
            # weak, so that a test can define its own abs, div, ...
            subprocess.run([OBJCOPY, '--weaken', f'{OUT}/rt/{o}'], check=True)
    h = hashlib.sha1()
    for f in ('rt.o', 'start.o'):
        h.update(open(f'{OUT}/rt/{f}', 'rb').read())
    h.update(open(f'{RT}/link.ld', 'rb').read())
    for d, _, fs in sorted(os.walk(f'{RT}/include')):
        for f in sorted(fs):
            h.update(open(f'{d}/{f}', 'rb').read())
    return h.hexdigest()[:12]

def norm(s):
    # diff -b: trailing blanks and runs of blanks don't count
    return '\n'.join(re.sub(r'[ \t]+', ' ', l).rstrip() for l in s.rstrip('\n').split('\n'))

def exec_marks(src):
    """(flags, xfail reason or None) from /* vcc-flags: */ and /* vcc-xfail: */"""
    fl = [x for m in re.finditer(r'/\*\s*vcc-flags:(.*?)\*/', src) for x in m.group(1).split()]
    m = re.search(r'/\*\s*vcc-xfail:(.*?)\*/', src, re.S)
    return fl, (' '.join(m.group(1).split()) if m else None)


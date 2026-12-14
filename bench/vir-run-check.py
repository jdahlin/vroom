#!/usr/bin/env python3
"""
The VIR interpreter against compiled code (doc/PLAN-vir-passes.md P1): every
function of the C suites that the interpreter runs without touching memory
outside its slots and without calls (virtest --run: `ok`, not `outside`), and
whose arguments and result are scalars, is called natively with the same
arguments; the result must be the interpreter's.

Each TU is compiled by vpp -c with -fvir-dump-after=canon (the units the
interpreter reads are the VIR that object was lowered from), its `main`
renamed, and linked by clang with a generated caller that runs each call in a
child process.  x86-64 runs on this host, arm64 under qemu-aarch64 with the
cross glibc (/usr/aarch64-linux-gnu).

  bench/vir-run-check.py [-j N] [-O L] [--target T] [--calls N] [PAT]
"""
import argparse, os, random, re, shutil, subprocess, sys, tempfile
from concurrent.futures import ThreadPoolExecutor
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from hostenv import BUILD, llvm

R = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SUITES = ['vcc', 'gcc-torture', 'tcc-tests2', 'c90']
RES = subprocess.run([llvm('clang'), '-print-resource-dir'], capture_output=True, text=True).stdout.strip() + '/include'
# the suites' flags (vtest's c_native_flags): the test runtime's headers, gcc's leniency for old code
FLAGS = ['-nostdinc', '-I', f'{R}/src/test/rt/include', '-isystem', RES, '-fno-PIE',
         '-w', '-Wno-error=implicit-function-declaration', '-Wno-error=implicit-int',
         '-Wno-error=int-conversion', '-Wno-error=incompatible-pointer-types',
         '-Wno-error=return-type', '-Wno-error=incompatible-function-pointer-types',
         '-fno-strict-aliasing', '-ffp-contract=off']


def sources(pat):
    out = []
    for s in SUITES:
        for root, _, files in os.walk(f'{R}/src/test/{s}'):
            for f in files:
                p = os.path.join(root, f)
                if f.endswith('.c') and (not pat or pat in p):
                    out.append(p)
    return sorted(out)


def units(stderr):
    """(function, unit text) of each '; function F after P' block"""
    parts = re.split(r'^; function (\S+) after \S+\n', stderr, flags=re.M)
    for k in range(1, len(parts), 2):
        text = parts[k + 1]
        m = re.search(r'^\}\n', text, re.M)
        yield parts[k], text[:m.end()] if m else text
CTYPE = {'int': 'long', 'f32': 'float', 'f64': 'double'}


def signature_of(unit, fn):
    """(argument groups, result) of fn's signature in its unit, or None"""
    sigs = dict(re.findall(r'^sig (%s\d+) = (.*)$', unit, re.M))
    m = re.search(r'^func @' + re.escape(fn) + r' (%s\d+)', unit, re.M)
    if not m or m[1] not in sigs:
        return None
    m2 = re.match(r'\((.*)\) -> (\S+)$', sigs[m[1]])
    if not m2:
        return None
    args = [a.strip() for a in m2[1].split(',') if a.strip()]
    if any(a not in CTYPE for a in args) or m2[2] not in ('int', 'f32', 'f64'):
        return None
    return args, m2[2]


def value(kind, rnd):
    if kind == 'int':
        return rnd.choice([0, 1, 2, 7, 100, -1, -100, 0x7fffffff, 0x80000000, rnd.getrandbits(64),
                           rnd.getrandbits(16)]) & (2**64 - 1)
    x = rnd.choice([0.0, 1.0, -2.5, 0.1, 1e9, rnd.uniform(-1000, 1000)])
    import struct
    if kind == 'f32':
        return struct.unpack('<I', struct.pack('<f', x))[0]
    return struct.unpack('<Q', struct.pack('<d', x))[0]


def is_nan(ty, bits):
    if ty == 'f32':
        return bits & 0x7f800000 == 0x7f800000 and bits & 0x7fffff
    if ty == 'f64':
        return bits & 0x7ff0000000000000 == 0x7ff0000000000000 and bits & 0xfffffffffffff
    return False


def literal(kind, bits):
    if kind == 'int':
        return f'(long){bits:#x}ul'
    if kind == 'f32':
        return f'bits_f32({bits:#x}u)'
    return f'bits_f64({bits:#x}ul)'


NARROW = {'_Bool', 'bool', 'char', 'signed char', 'unsigned char', 'short', 'unsigned short',
          'short int', 'unsigned short int', 'int', 'signed int', 'unsigned int', 'unsigned', 'signed'}


FUNCTION_DECL = re.compile(r"FunctionDecl .* (\w+) '([^']*)'(?::'([^']*)')?")
TYPEDEF_DECL = re.compile(r"TypedefDecl .* (\w+) '([^']*)'(?::'([^']*)')?")


def narrow_returns(a, src):
    """the functions of src whose C return type is an integer of 32 bits or fewer (clang's AST,
    read as a stream: the ABI leaves the upper half of such a result undefined on arm64)"""
    out, typedefs, returns = set(), {}, []
    with subprocess.Popen([llvm('clang'), f'--target={a.target}', '-w', '-fsyntax-only', '-Xclang',
                           '-ast-dump', '-fno-color-diagnostics', f'-I{R}/src/test/rt', src],
                          stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, text=True,
                          errors='replace') as p:
        for line in p.stdout:
            if 'TypedefDecl' in line and (m := TYPEDEF_DECL.search(line)):
                # (a name defined twice differently: no return is classified through it)
                target = m[3] or m[2]
                typedefs[m[1]] = target if typedefs.get(m[1], target) == target else None
            elif 'FunctionDecl' in line and (m := FUNCTION_DECL.search(line)):
                ty = m[3] or m[2]
                if ' (' in ty:
                    returns.append((m[1], ty.split(' (', 1)[0]))
    if p.returncode:
        return None                     # (declarations after the error are missing)
    for name, ret in returns:
        ret = ret.replace('const ', '').replace('volatile ', '').strip()
        for _ in range(8):
            if ret not in typedefs or typedefs[ret] is None:
                break
            ret = typedefs[ret].replace('const ', '').strip()
        if ret in typedefs and typedefs[ret] is None:
            continue
        if ret in NARROW or ret.startswith('enum '):
            out.add(name)
    return out


def interpret(a, path, args):
    try:
        p = subprocess.run([f'{a.bin}/virtest', '--run', '--args', ','.join(str(x) for x in args), path],
                           capture_output=True, text=True, timeout=60)
    except subprocess.TimeoutExpired:
        return 'virtest timed out (60 s)', None
    if p.returncode:
        return f'virtest exit {p.returncode}: {p.stderr.strip()}', None
    head = p.stdout.split('\n', 1)[0]
    m = re.search(r'^ret (\S+):0x([0-9a-f]+)$', p.stdout, re.M)
    return head, m


def one(a, src):
    rel = os.path.relpath(src, f'{R}/src/test')
    work = tempfile.mkdtemp(dir=a.tmp)
    try:
        obj = f'{work}/t.o'
        p = subprocess.run([f'{a.bin}/vpp', f'--target={a.target}', f'-O{a.O}'] + FLAGS +
                           ['-fvir-dump-after=canon', '-c', '-o', obj, src],
                           capture_output=True, text=True, errors='replace', timeout=120)
        if p.returncode < 0:
            return rel, [('vpp', f'killed by signal {-p.returncode}: {p.stderr.strip()[-300:]}')], 0
        if p.returncode:
            return rel, [], 0                   # (a test vcc rejects: not this harness's)
        narrow = set()
        if a.target.startswith('aarch64'):
            narrow = narrow_returns(a, src)
            if narrow is None:          # (no return types: arm64's results cannot be compared)
                if a.verbose:
                    print(f'note: {rel}: clang -ast-dump failed', file=sys.stderr)
                return rel, [], 0
        sections = subprocess.run([llvm('llvm-readelf'), '-S', obj], capture_output=True, text=True).stdout
        if re.search(r'\.(init_array|fini_array|ctors)\b', sections):
            return rel, [], 0                   # (code runs before the caller's main)
        nm = subprocess.run([llvm('llvm-nm'), '--defined-only', obj], capture_output=True, text=True).stdout
        globals_ = set(re.findall(r'^\S+ T (\S+)$', nm, re.M))
        cases, bad = [], []
        for fn, unit in units(p.stderr):
            if fn == 'main' or fn not in globals_:
                continue
            sig = signature_of(unit, fn)
            if not sig or re.search(r'^\s*(\S+ = )?(call|invoke)\b', unit, re.M):
                continue                        # (a call's stub result is not the native one)
            path = f'{work}/{fn}.vir'
            with open(path, 'w') as f:
                f.write(unit)
            rnd = random.Random(f'{rel}/{fn}')
            for k in range(a.calls):
                args = [value(t, rnd) for t in sig[0]]
                head, m = interpret(a, path, args)
                if head.startswith('virtest'):
                    bad.append((fn, head))
                    break
                if not head.endswith(': ok') or not m or m[1] == 'ptr':
                    continue                    # outside memory, UB, unsupported: the next sample
                cases.append((fn, sig, args, m[1], int(m[2], 16), fn in narrow))
        if not cases:
            return rel, bad, 0          # (an interpreter failure stays one)
        lines = ['#include <stdio.h>', '#include <string.h>', '#include <unistd.h>', '#include <sys/wait.h>',
                 '#define CALL(i, body) do { fflush(stdout); pid_t c = fork(); if (!c) { body; fflush(stdout); _exit(0); } int st; waitpid(c, &st, 0); if (st) printf("%d status:%x\\n", i, st); } while (0)',
                 'static float bits_f32(unsigned b) { float f; memcpy(&f, &b, 4); return f; }',
                 'static double bits_f64(unsigned long b) { double d; memcpy(&d, &b, 8); return d; }']
        for fn in sorted({c[0] for c in cases}):
            sig = next(c[1] for c in cases if c[0] == fn)
            ret = {'int': 'unsigned long', 'f32': 'float', 'f64': 'double'}[sig[1]]
            lines.append(f'extern {ret} {fn}({", ".join(CTYPE[t] for t in sig[0]) or "void"});')
        lines.append('int main(void) {')
        for i, (fn, sig, args, ty, _, _) in enumerate(cases):
            call = f'{fn}({", ".join(literal(t, x) for t, x in zip(sig[0], args))})'
            if sig[1] == 'int':
                lines.append(f'  CALL({i}, unsigned long r = {call}; printf("%d %lx\\n", {i}, r));')
            elif sig[1] == 'f32':
                lines.append(f'  CALL({i}, float r = {call}; unsigned b; memcpy(&b, &r, 4); printf("%d %x\\n", {i}, b));')
            else:
                lines.append(f'  CALL({i}, double r = {call}; unsigned long b; memcpy(&b, &r, 8); printf("%d %lx\\n", {i}, b));')
        lines.append('  return 0;\n}')
        with open(f'{work}/caller.c', 'w') as f:
            f.write('\n'.join(lines) + '\n')
        subprocess.run([llvm('llvm-objcopy'), '--redefine-sym', 'main=vir_check_original_main', obj],
                       check=True)
        p = subprocess.run([llvm('clang'), f'--target={a.target}', '-no-pie', '-w', f'{work}/caller.c', obj,
                            '-lm', '-o', f'{work}/t'],
                           capture_output=True, text=True)
        if p.returncode:                # (the suites' runtime, rt/, is not linked)
            if a.verbose:
                print(f'note: {rel}: not linked: {p.stderr.strip().splitlines()[:1]}', file=sys.stderr)
            return rel, bad, 0
        try:
            p = subprocess.run(a.runner + [f'{work}/t'], capture_output=True, text=True, timeout=120,
                               start_new_session=True)
        except subprocess.TimeoutExpired as e:
            return rel, [('run', f'timeout ({e})')], 0
        status = f'exit status {p.returncode}'
        got = dict(l.split() for l in p.stdout.splitlines() if len(l.split()) == 2)
        for i, (fn, sig, args, ty, want, extended) in enumerate(cases):
            have = got.get(str(i))
            mask = 2**64 - 1
            if ty in ('i32', 'f32'):
                mask = 2**32 - 1
            if have is not None and not have.startswith('status') and a.target.startswith('aarch64') \
                    and ty == 'i64' and extended and int(have, 16) & 0xffffffff == want & 0xffffffff \
                    and want in (want & 0xffffffff, (want & 0xffffffff) | 0xffffffff00000000):
                # (a C function returning 32 bits or fewer, per clang, whose result VIR extends:
                # the arm64 lowering returns the 32 bits only, as AAPCS64 lets it; the upper
                # half is whatever the register held)
                mask = 0xffffffff
            if have is not None and not have.startswith('status') and is_nan(ty, int(have, 16)) \
                    and is_nan(ty, want):
                continue                        # (a NaN's sign and payload are unspecified, 7.4.2)
            if have is None or have.startswith('status') or (int(have, 16) & mask) != (want & mask):
                bad.append((fn, f'args {[hex(x) for x in args]}: interpreter {ty}:{want:#x}, native {have or status}'))
        return rel, bad, len(cases)
    finally:
        if not os.environ.get('KEEP'):
            shutil.rmtree(work, ignore_errors=True)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('-j', type=int, default=6)
    ap.add_argument('-O', default='2')
    ap.add_argument('--calls', type=int, default=4, help='argument sets per function')
    ap.add_argument('--target', default='x86_64-linux-gnu')
    ap.add_argument('--bin-dir', default=os.environ.get('VCC_BIN', BUILD))
    ap.add_argument('-v', dest='verbose', action='store_true', help='say which TUs did not link')
    ap.add_argument('pat', nargs='?')
    a = ap.parse_args()
    a.bin = os.path.abspath(a.bin_dir)
    a.tmp = tempfile.mkdtemp()
    a.runner = []
    if a.target.startswith('aarch64') and os.uname().machine != 'aarch64':
        a.runner = ['qemu-aarch64', '-L', '/usr/aarch64-linux-gnu']
    keep = os.environ.get('KEEP')
    srcs = sources(a.pat)
    total = failed = functions = 0
    with ThreadPoolExecutor(a.j) as ex:
        for rel, bad, n in ex.map(lambda s: one(a, s), srcs):
            total += n
            functions += bool(n)
            for fn, why in bad:
                failed += 1
                print(f'FAIL {rel} {fn}: {why}')
    if not keep:
        shutil.rmtree(a.tmp, ignore_errors=True)
    else:
        print('kept', a.tmp)
    print(f'vir-run-check: {total} calls in {functions} TUs, {failed} differ')
    if not total:
        print('vir-run-check: no call was checked (vpp, linking or the pattern)')
        return 1
    return 1 if failed else 0


if __name__ == '__main__':
    sys.exit(main())

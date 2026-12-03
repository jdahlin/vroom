#!/usr/bin/env python3
"""Per-function stack frames of one TU: vpp -S against clang -S.

  bench/frame-sizes.py [--top N] [--save F] COMMAND...

COMMAND is the TU's clang command line (without -c/-o/-MD/-MF; they are
dropped if present), run from the current directory.  The frame of a function
is what its prologue takes from the stack: pushes and `subq $N, %rsp`
(x86-64), `stp ..., [sp, #-N]!` and `sub sp, sp, #N` (arm64), without the
return address.  Prints the totals over functions
that both compilers emit and the functions where vcc's frame exceeds clang's
the most.  V8's commands: `ninja -C work/v8-root/v8/out/clang -t commands`.
"""
import argparse
import os
import re
import subprocess
import sys
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
VPP = os.environ.get('VCC_BIN', os.path.join(ROOT, 'build/linux/src')) + '/vpp'

LABEL = re.compile(r'^([A-Za-z_.$][\w.$]*):')
X64_SUB = re.compile(r'^\s*subq\s+\$(\d+),\s*%rsp')
X64_PUSH = re.compile(r'^\s*pushq\s+%')
X64_KEEP = re.compile(r'^\s*(#|\.|movq\s+%rsp,\s*%rbp|endbr64)')
A64_SUB = re.compile(r'^\s*sub\s+sp,\s*sp,\s*#(\d+)')
A64_STP = re.compile(r'^\s*stp\s+.*\[sp,\s*#-(\d+)\]!')
A64_KEEP = re.compile(r'^\s*(\.|mov\s+x29,\s*sp|add\s+x29,\s*sp|bti|paciasp|stp\s)')


def frames(asm):
    """{function: bytes the prologue takes from the stack (pushes, stp!, sub)}"""
    out = {}
    current = None
    functions = set(re.findall(r'^\s*\.type\s+([^,\s]+),\s*@function', asm,
                               re.M))
    for line in asm.splitlines():
        m = LABEL.match(line)
        if m and m.group(1) in functions:
            current = m.group(1)
            out[current] = 0
            continue
        if current is None or not line.strip():
            continue
        if X64_PUSH.match(line):
            out[current] += 8
            continue
        m = X64_SUB.match(line) or A64_SUB.match(line) or A64_STP.match(line)
        if m:
            out[current] += int(m.group(1))
            continue
        if X64_KEEP.match(line) or A64_KEEP.match(line):
            continue
        current = None
    return out


def strip(words):
    out = []
    rest = iter(words)
    for w in rest:
        if w in ('-o', '-MF'):
            next(rest)
        elif w not in ('-c', '-MD', '-MMD'):
            out.append(w)
    return out


def compile_s(compiler, args):
    with tempfile.NamedTemporaryFile(suffix='.s') as t:
        r = subprocess.run([compiler] + args + ['-S', '-o', t.name],
                           capture_output=True, text=True)
        if r.returncode:
            sys.exit(f'{compiler} failed:\n{r.stderr[-2000:]}')
        return open(t.name).read()


def main():
    p = argparse.ArgumentParser()
    p.add_argument('--top', type=int, default=10)
    p.add_argument('--clang', default=None)
    p.add_argument('command', nargs=argparse.REMAINDER)
    a = p.parse_args()
    words = strip(a.command)
    clang = a.clang or words[0]
    args = words[1:]
    ours = frames(compile_s(VPP, args))
    theirs = frames(compile_s(clang, args))
    both = sorted(set(ours) & set(theirs))
    tv = sum(ours[f] for f in both)
    tc = sum(theirs[f] for f in both)
    framed = sum(1 for f in both if ours[f])
    print(f'functions: {len(both)} (vcc {len(ours)}, clang {len(theirs)}); '
          f'with a frame in vcc: {framed}')
    print(f'total frame bytes: vcc {tv}, clang {tc} '
          f'({tv / max(tc, 1):.2f}x)')
    worst = sorted(both, key=lambda f: theirs[f] - ours[f])[:a.top]
    for f in worst:
        print(f'  {ours[f]:6d} {theirs[f]:6d}  {f}')


if __name__ == '__main__':
    main()

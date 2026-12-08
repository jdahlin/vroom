#!/usr/bin/env python3
"""perf-diff: where one build of a program spends its cycles beyond another's, by source line.

    bench/perf-diff.py [--cwd DIR] [--top N] [--asm N] [--event E] A B -- ARGS...

A and B are the same program built by two compilers (or one compiler at two revisions), both
with -g.  Each runs ARGS under `perf record -e cycles:u`; every sample's address is taken to the
innermost source line its debug information names (inlined code counts for the line it was
written on, so builds that inline differently still line up), and the lines are ranked by B's
cycles minus A's.  For each of the top lines, both builds' instructions at it are shown with
their cycles, hottest first.

Also a check of the debug information itself (dogfooding vcc's -g): the share of each build's
cycles at an address with no line, and with no function name, at the end.  Where B has many more
of those than A, its line tables or inline frames are the thing to fix first.

    bench/stockfish/run.py --arch avx2 -O 3 -g
    bench/perf-diff.py --cwd work/stockfish/src build/stockfish/avx2-g/clang-O3/stockfish \\
        build/stockfish/avx2-g/vcc-O3/stockfish -- bench 16 1 13 default depth

Needs perf and llvm-symbolizer (llvm-symbolizer-23 or the first on PATH) and llvm-objdump.
"""
import argparse
import collections
import os
import re
import shutil
import subprocess
import sys
import tempfile


def tool(names):
    for n in names:
        p = shutil.which(n)
        if p:
            return p
    sys.exit('perf-diff: none of %s on PATH' % ', '.join(names))


def record(binary, args, cwd, event, out):
    """{address: cycles} of binary's own code, from perf's samples (periods summed)"""
    data = os.path.join(out, os.path.basename(os.path.dirname(binary)) + '.data')
    p = subprocess.run(['perf', 'record', '-q', '-e', event, '-o', data, binary] + args,
                       cwd=cwd, stdout=subprocess.DEVNULL, stderr=subprocess.PIPE, text=True)
    if p.returncode:
        sys.exit('perf-diff: %s failed:\n%s' % (binary, p.stderr[-2000:]))
    p = subprocess.run(['perf', 'script', '-i', data, '-F', 'period,ip,dso', '--show-mmap-events'],
                       capture_output=True, text=True)
    real = os.path.realpath(binary)
    cycles = collections.Counter()
    other = 0
    for line in p.stdout.splitlines():
        m = re.match(r'\s*(\d+)\s+([0-9a-f]+)\s+\((.*)\)', line)
        if not m:
            continue
        period, ip, dso = int(m[1]), int(m[2], 16), m[3]
        if os.path.realpath(dso) == real:
            cycles[ip] += period
        else:
            other += period
    return cycles, other


def symbolize(binary, addresses, symbolizer):
    """{address: (file:line, function)} for the innermost frame of each address"""
    addresses = sorted(addresses)
    p = subprocess.run([symbolizer, '--obj=' + binary, '--inlines',
                        '--functions=linkage', '--demangle'],
                       input=''.join('0x%x\n' % a for a in addresses),
                       capture_output=True, text=True)
    blocks = p.stdout.split('\n\n')
    out = {}
    for a, block in zip(addresses, blocks):
        lines = [l for l in block.strip().splitlines() if l]
        function, where = '??', '??:0'
        if len(lines) >= 2:
            function, where = lines[0], lines[1]
        where = re.sub(r':\d+$', '', where)  # (the column)
        if where.startswith('??') or where.endswith(':0'):
            where = '?'
        out[a] = (where, function)
    return out


def disassemble(binary, objdump, addresses):
    """{address: instruction text} for the given addresses"""
    want = set(addresses)
    text = {}
    p = subprocess.run([objdump, '-d', '--no-show-raw-insn', binary],
                       capture_output=True, text=True)
    for line in p.stdout.splitlines():
        m = re.match(r'\s*([0-9a-f]+):\s+(.*)', line)
        if m and int(m[1], 16) in want:
            text[int(m[1], 16)] = re.sub(r'\s+', ' ', m[2]).strip()
    return text


def short(path):
    parts = path.split('/')
    return '/'.join(parts[-2:]) if len(parts) > 2 else path


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument('a')
    ap.add_argument('b')
    ap.add_argument('args', nargs='*')
    ap.add_argument('--cwd', default='.')
    ap.add_argument('--top', type=int, default=25)
    ap.add_argument('--asm', type=int, default=6, help='instructions shown per build and line')
    ap.add_argument('--event', default='cycles:u')
    a = ap.parse_args()
    symbolizer = tool(['llvm-symbolizer-23', 'llvm-symbolizer'])
    objdump = tool(['llvm-objdump-23', 'llvm-objdump'])
    builds = [os.path.abspath(a.a), os.path.abspath(a.b)]
    names = [os.path.basename(os.path.dirname(b)) or b for b in builds]
    per_line = [collections.Counter(), collections.Counter()]
    insns = [collections.defaultdict(list), collections.defaultdict(list)]
    totals = []
    with tempfile.TemporaryDirectory(dir=os.path.join(os.path.dirname(__file__), '..', 'build')) as tmp:
        for k, binary in enumerate(builds):
            cycles, other = record(binary, a.args, a.cwd, a.event, tmp)
            where = symbolize(binary, cycles, symbolizer)
            text = disassemble(binary, objdump, cycles)
            no_line = no_function = 0
            for ip, c in cycles.items():
                line, function = where[ip]
                no_line += c * (line == '?')
                no_function += c * (function.startswith('??'))
                per_line[k][line] += c
                insns[k][line].append((c, ip, text.get(ip, '?'), function))
            totals.append((sum(cycles.values()), other, no_line, no_function))
    lines = set(per_line[0]) | set(per_line[1])
    ranked = sorted(lines, key=lambda l: per_line[1][l] - per_line[0][l], reverse=True)
    m = 1e6
    print('%-44s %10s %10s %10s' % ('line (M %s)' % a.event, names[0], names[1], 'delta'))
    for l in ranked[:a.top]:
        print('%-44s %10.0f %10.0f %+10.0f' % (short(l)[-44:], per_line[0][l] / m,
                                              per_line[1][l] / m,
                                              (per_line[1][l] - per_line[0][l]) / m))
    for l in ranked[:a.top]:
        print('\n== %s: %+.0f M' % (l, (per_line[1][l] - per_line[0][l]) / m))
        for k in (0, 1):
            rows = sorted(insns[k][l], reverse=True)[:a.asm]
            print('  %s, %.0f M in %d instructions%s' % (
                names[k], per_line[k][l] / m, len(insns[k][l]),
                ' (%s)' % rows[0][3][:70] if rows else ''))
            for c, ip, t, _ in rows:
                print('    %8.1f  %x  %s' % (c / m, ip, t))
    print('\ndebug information (share of the program\'s own cycles):')
    for k in (0, 1):
        total, other, no_line, no_function = totals[k]
        print('  %-12s %8.0f M own, %8.0f M in libraries; no line %5.1f%%, no function %5.1f%%'
              % (names[k], total / m, other / m, 100 * no_line / max(total, 1),
                 100 * no_function / max(total, 1)))


if __name__ == '__main__':
    main()

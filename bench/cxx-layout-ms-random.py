#!/usr/bin/env python3
"""Random records, bit-fields, bases and member pointers: sizes, alignments and
offsets of vpp's Microsoft x64 layout against clang's (static_assert per record).
A record vpp does not lay out yet is a refusal, not a failure."""
import argparse
import pathlib
import random
import re
import subprocess
import sys
import tempfile

ROOT = pathlib.Path(__file__).resolve().parent.parent
FIELD_TYPES = [('char', 8), ('signed char', 8), ('unsigned char', 8),
               ('short', 16), ('unsigned short', 16), ('int', 32),
               ('unsigned', 32), ('long long', 64),
               ('unsigned long long', 64), ('bool', 8), ('long', 32)]
PLAIN = ['char', 'short', 'int', 'long long', 'double', 'float', 'bool',
         'void*', 'unsigned char']
PREFIX = ['struct E0 {}; struct E1 {}; struct E2 { };',
          'struct N0 { char c; }; struct N1 { int i; };',
          'struct N2 { double d; short s; };']


def bit_field_records(rng, count):
    out, offsets = [], []
    for i in range(count):
        kind = rng.choice(['struct', 'struct', 'struct', 'union'])
        members = []
        for j in range(rng.randint(1, 7)):
            if rng.random() < 0.65:
                t, bits = rng.choice(FIELD_TYPES)
                w = rng.randint(0, bits)
                if rng.random() < 0.15:
                    w = 0
                name = '' if w == 0 or rng.random() < 0.1 else f'b{j}'
                members.append(f'{t} {name} : {w};')
            else:
                members.append(f'{rng.choice(PLAIN)} p{j};')
                offsets.append((f'S{i}', f'p{j}'))
        out.append(f'{kind} S{i} {{ {" ".join(members)} }};')
    return out, offsets, [f'S{i}' for i in range(count)]


def base_records(rng, count):
    out, offsets, classes = [], [], []
    for i in range(count):
        pool = ['E0', 'E1', 'E2', 'N0', 'N1', 'N2']
        pool += [c for c in classes if rng.random() < 0.3]
        bases = rng.sample(pool, min(rng.randint(0, 3), len(pool)))
        members = []
        for j in range(rng.randint(0, 3)):
            r = rng.random()
            if r < 0.6:
                members.append(f'{rng.choice(PLAIN)} m{j};')
                offsets.append((f'B{i}', f'm{j}'))
            elif r < 0.8:
                members.append(f'int B{i}::*dp{j};')
            elif r < 0.9:
                members.append(f'void (B{i}::*fp{j})();')
            else:
                members.append(f'int arr{j}[{rng.randint(0, 3)}];')
        clause = ''
        if bases:
            clause = ' : ' + ', '.join('public ' + b for b in bases)
        out.append(f'struct B{i}{clause} {{ {" ".join(members)} }};')
        classes.append(f'B{i}')
    return out, offsets, classes


def packed_records(rng, count):
    out, offsets = [], []
    for i in range(count):
        members = []
        for j in range(rng.randint(1, 4)):
            members.append(f'{rng.choice(PLAIN)} p{j};')
            offsets.append((f'P{i}', f'p{j}'))
        out.append(f'struct __attribute__((packed)) P{i} {{ {" ".join(members)} }};')
    return out, offsets, [f'P{i}' for i in range(count)]


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--vpp', type=pathlib.Path, default=ROOT / 'build/linux/src/vpp')
    p.add_argument('--clang', default='/usr/lib/llvm-23/bin/clang++')
    p.add_argument('--seeds', type=int, default=4)
    p.add_argument('--count', type=int, default=300)
    args = p.parse_args()
    failures = refusals = checked = 0
    with tempfile.TemporaryDirectory() as tmp:
        for seed in range(1, args.seeds + 1):
            rng = random.Random(seed)
            lines, offsets, classes = list(PREFIX), [], []
            for make in (bit_field_records, base_records, packed_records):
                recs, offs, cls = make(rng, args.count)
                lines += recs
                offsets += offs
                classes += cls
            probes = []
            for c in classes:
                probes.append(f'extern "C" unsigned sz{c} = sizeof({c}); '
                              f'extern "C" unsigned al{c} = alignof({c});')
            for c, m in offsets:
                probes.append(f'extern "C" unsigned of{c}_{m} = __builtin_offsetof({c}, {m});')
            probe = pathlib.Path(tmp) / 'probe.cpp'
            probe.write_text('\n'.join(lines + probes) + '\n')
            r = subprocess.run([args.clang, '--target=x86_64-pc-windows-msvc',
                                '-std=c++20', '-S', '-emit-llvm', '-w', '-o',
                                '-', str(probe)], text=True, capture_output=True)
            if r.returncode:
                sys.exit(r.stderr[:2000])
            vals = dict(re.findall(r'@(\w+) = dso_local global i32 (\d+)', r.stdout))
            checks = []
            for c in classes:
                checks.append(f'static_assert(sizeof({c}) == {vals["sz" + c]} && '
                              f'alignof({c}) == {vals["al" + c]}, "{c}");')
            for c, m in offsets:
                checks.append(f'static_assert(__builtin_offsetof({c}, {m}) == '
                              f'{vals["of" + c + "_" + m]}, "{c}.{m}");')
            test = pathlib.Path(tmp) / 'check.cpp'
            test.write_text('\n'.join(lines + checks) + '\n')
            v = subprocess.run([str(args.vpp), '--target=x86_64-pc-windows-msvc',
                                '-x', 'c++', '-std=c++20', '-fsyntax-only',
                                str(test)], text=True, capture_output=True)
            checked += len(classes)
            for line in v.stderr.splitlines():
                if 'static assertion failed' in line:
                    failures += 1
                    if failures <= 10:
                        print(f'seed {seed}: {line}')
                        name = re.search(r'failed: (\w+)', line)
                        if name:
                            for text in lines:
                                if re.match(rf'struct (__attribute__\(\(packed\)\) )?{name.group(1)}\b', text):
                                    print('   ', text)
                elif 'impl.msvc.layout' in line:
                    refusals += 1
    print(f'{checked} records, {failures} differ from clang, {refusals} refused')
    sys.exit(1 if failures else 0)


main()

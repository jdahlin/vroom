#!/usr/bin/env python3
"""src/test/asm-shape: C or C++ (.cpp) in, assembly checked.  Each file's header comment says why the code
should have that shape, then: TARGET: triple; WITH: function: regex (an instruction
mnemonic that must appear); WITHOUT: function: regex (must not); NO-OPERAND: function:
regex (no instruction's operands may contain it); TEXT / NO-TEXT: function: regex (the function's
instructions, one "\tmnemonic\toperands" line each, must / must not match it: a sequence);
MATCH: function: regex and NO-MATCH: function: regex (Python regex over the function's whole
assembly text, instructions as "\\tmnemonic\\toperands" lines).  Compiled at -O2, or at
the level of LEVEL: -O3; FLAGS: more options (-g: the .loc lines are in the text).
ORDER: f g h (those functions are defined in that order in the output, others between them
allowed).
[--bin-dir DIR]"""
import argparse, glob, os, re, subprocess, sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))


def functions(asm):
    """{name: [(mnemonic, operands)]} from vpp -S"""
    found, name = {}, None
    for line in asm.splitlines():
        label = re.match(r'(\w+):', line)
        insn = re.match(r'\t([a-z][\w.]*)\s*(.*)', line)
        if label:
            name = label[1]
            found[name] = []
        elif name and insn:
            found[name].append((insn[1], insn[2]))
    return found


def function_texts(asm):
    """{name: the function's assembly text}"""
    found, name = {}, None
    for line in asm.splitlines():
        label = re.match(r'(\w+):', line)
        if label:
            name = label[1]
            found[name] = []
        elif name:
            found[name].append(line)
    return {k: '\n'.join(v) + '\n' for k, v in found.items()}


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--bin-dir', default=os.environ.get('VCC_BIN') or os.path.join(ROOT, 'build', 'linux', 'src'))
    vpp = os.path.join(ap.parse_args().bin_dir, 'vpp')
    checks, bad = 0, 0
    shapes = os.path.join(ROOT, 'src', 'test', 'asm-shape')
    for path in sorted(glob.glob(os.path.join(shapes, '*.c')) + glob.glob(os.path.join(shapes, '*.cpp'))):
        text = open(path).read()
        target = re.search(r'^ \* TARGET: (\S+)$', text, re.M)[1]
        extra = re.search(r'^ \* FLAGS: (.+)$', text, re.M)
        flags = extra[1].split() if extra else []
        level = re.search(r'^ \* LEVEL: (-O\d)$', text, re.M)
        p = subprocess.run([vpp, '--target=' + target, level[1] if level else '-O2', *flags, '-S', path, '-o', '-'], capture_output=True, text=True)
        if p.returncode:
            sys.exit(f'{path}:\n{p.stderr}')
        found = functions(p.stdout)
        texts = function_texts(p.stdout)
        defined = list(found)
        for names in re.findall(r'^ \* ORDER: (.+)$', text, re.M):
            checks += 1
            want = names.split()
            if all(n in defined for n in want) and [defined.index(n) for n in want] == sorted(defined.index(n) for n in want):
                continue
            bad += 1
            print(f'{os.path.relpath(path, ROOT)}: ORDER: {names}: got {[n for n in defined if n in want]}')
        for kind, name, pattern in re.findall(r'^ \* (MATCH|NO-MATCH): (\w+): (.+)$', text, re.M):
            checks += 1
            body = texts.get(name)
            if body is not None and bool(re.search(pattern, body)) == (kind == 'MATCH'):
                continue
            bad += 1
            print(f'{os.path.relpath(path, ROOT)}: {kind}: {name}: {pattern}: got {body}')
        for kind, name, pattern in re.findall(r'^ \* (WITH|WITHOUT|NO-OPERAND|TEXT|NO-TEXT): (\w+): (.+)$', text, re.M):
            checks += 1
            insns = found.get(name)
            if kind in ('TEXT', 'NO-TEXT'):
                listing = ''.join(f'\t{i}\t{o}\n' for i, o in insns or [])
                hit = re.search(pattern, listing) is not None
            elif kind == 'NO-OPERAND':
                hit = any(re.search(pattern, operands) for _, operands in insns or [])
            else:
                hit = any(re.match(f'(?:{pattern})[bwlq]?$', i) for i, _ in insns or [])
            if insns and hit == (kind in ('WITH', 'TEXT')):
                continue
            bad += 1
            print(f'{os.path.relpath(path, ROOT)}: {kind}: {name}: {pattern}: got {insns}')
    print(f'asm-shape: {checks - bad}/{checks} as expected')
    return 1 if bad or not checks else 0


if __name__ == '__main__':
    sys.exit(main())

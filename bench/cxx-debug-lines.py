#!/usr/bin/env python3
"""cxx-debug-lines.py: -g line tables of C++ (src/test/cxx/debug-lines).

Each program is compiled by vpp (also with -fvir-cxx=only, the direct
builder) and clang++ -g -c at -O0: every line marked
"// row", in the program and the headers beside it, has a line-table row in
both, llvm-dwarfdump verifies vcc's object, and the object's functions are
the ones its DW_TAG_subprogram entries name.  A line marked "// norow" has
no row in either, at -O0 and at -O2 (the body of a nodebug function inlined:
its code is at the caller's line).
"""
import glob, importlib.util, os, re, subprocess, sys, tempfile

B = os.path.dirname(os.path.abspath(__file__))
spec = importlib.util.spec_from_file_location('ct', f'{B}/vcc-ctests.py')
ct = importlib.util.module_from_spec(spec)
spec.loader.exec_module(ct)

TESTS = f'{os.path.dirname(B)}/src/test/cxx/debug-lines'
DWARFDUMP = ct.llvm('llvm-dwarfdump')


def rows(obj):
    """(file name, line) of every line-table row"""
    out = subprocess.run([DWARFDUMP, '--debug-line', obj], capture_output=True,
                         text=True, check=True).stdout
    names, found = {}, set()
    index = None
    for line in out.splitlines():
        if m := re.match(r'file_names\[\s*(\d+)\]:', line):
            index = int(m[1])
        elif m := re.match(r'\s+name: "(.*)"', line):
            names[index] = os.path.basename(m[1])
        elif line.startswith('0x'):
            parts = line.split()
            found.add((names.get(int(parts[3])), int(parts[1])))
    return found


def undescribed(obj):
    """the functions obj defines and the ones its subprograms name, where
    they differ"""
    out = subprocess.run([DWARFDUMP, '--debug-info', obj], capture_output=True,
                         text=True, check=True).stdout
    entries = {}
    for entry in re.split(r'\n(?=0x[0-9a-f]+: )', out):
        if m := re.match(r'(0x[0-9a-f]+):\s+DW_TAG_subprogram', entry.lstrip('\n')):
            entries[int(m[1], 16)] = entry
    described = set()
    for entry in entries.values():
        if 'DW_AT_low_pc' not in entry:
            continue  # (a member's declaration in its class)
        if m := re.search(r'DW_AT_specification\s+\((0x[0-9a-f]+)', entry):
            entry = entries[int(m[1], 16)]
        names = dict(re.findall(r'DW_AT_(name|linkage_name)\s+\("(.*?)"\)', entry))
        described.add(names.get('linkage_name', names.get('name')))
    nm = subprocess.run([ct.llvm('llvm-nm'), '--defined-only', obj],
                        capture_output=True, text=True, check=True).stdout
    defined = {p[2] for p in map(str.split, nm.splitlines())
               if len(p) == 3 and p[1] in 'tTW' and not p[2].startswith('.')}
    return sorted(defined ^ described)


def marked(source, mark):
    """the lines marked `// MARK` in source and the headers beside it that it includes"""
    with open(source) as f:
        text = f.read()
    headers = [h for h in glob.glob(f'{TESTS}/*.h') if f'"{os.path.basename(h)}"' in text]
    for path in [source] + headers:
        with open(path) as f:
            for number, text in enumerate(f, 1):
                if text.rstrip().endswith('// ' + mark):
                    yield os.path.basename(path), number


def main():
    failed = lines = 0
    sources = sorted(glob.glob(f'{TESTS}/*.cpp'))
    with tempfile.TemporaryDirectory() as tmp:
        for source in sources:
            wanted, unwanted = set(marked(source, 'row')), set(marked(source, 'norow'))
            lines += len(wanted) + len(unwanted)
            for who, compiler, flags in (
                    ('vcc-direct', ct.VPP, ['-fvir-cxx=only']), ('vcc', ct.VPP, []),
                    ('clang', ct.llvm('clang++'), [])):
                obj = f'{tmp}/{who}.o'
                for level in ('-O2', '-O0'):
                    subprocess.run([compiler, *flags, '-g', level, '-c', source, '-o', obj], check=True)
                    if extra := unwanted & rows(obj):
                        print(f'FAIL {who} {level} {os.path.basename(source)}: a row for {sorted(extra)}')
                        failed += 1
                if missing := wanted - rows(obj):
                    print(f'FAIL {who} {os.path.basename(source)}: no row for {sorted(missing)}')
                    failed += 1
            for who in ('vcc', 'vcc-direct'):
                if odd := undescribed(f'{tmp}/{who}.o'):
                    print(f'FAIL {who} {os.path.basename(source)}: functions and subprograms differ: {odd}')
                    failed += 1
                if subprocess.run([DWARFDUMP, '--verify', f'{tmp}/{who}.o'], capture_output=True).returncode:
                    print(f'FAIL {who} {os.path.basename(source)}: llvm-dwarfdump --verify')
                    failed += 1
    print(f'cxx-debug-lines: {len(sources)} programs, {lines} lines, {failed} failures')
    sys.exit(bool(failed))


main()

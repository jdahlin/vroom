#!/usr/bin/env python3
"""The standard's examples as test files for the C++ parser
(doc/PLAN-cxx-parse.md, V2).

  bench/cxx-spec-examples.py                 write every annotated example
  bench/cxx-spec-examples.py --check         ... compare instead of writing
  bench/cxx-spec-examples.py --add LABEL...  annotate a subclause's examples
  bench/cxx-spec-examples.py --extract       the table from edited files
  bench/cxx-spec-examples.py --list [CLAUSE] examples per subclause

Each code block of an example in work/spec/cxx-spec/CLAUSE/LABEL.md becomes
work/spec/parse-examples/LABEL/N.cpp (bench/hostenv.py SPEC), N counting
the subclause's examples from 1 (the standard's own numbering), which
bench/cxx-parse.py runs.  They are not in the tree, as the standard's text
is not (no licence to redistribute it): what is ours is,
src/test/cxx/parse/spec-annotations.tsv, a line per edit

    FILE <tab> LINE <tab> OP <tab> TEXT

with OP one of `needs` and `status` (the file's second and third lines),
`append` (TEXT after line LINE of the standard's example, as rendered here),
`insert` (a line TEXT before line LINE; one past the end appends) and
`blank` (TEXT in place of the blank line LINE).  Every file listed there is
written; a subclause without a line is not a test yet.  An example is a
translation unit of its own: concatenated, the examples of a subclause
redeclare each other's names, and inside a namespace they would mean
something else.

A file starts with where it is from and two lines to fill in by hand once
the step that parses it is written:

    // [dcl.ambig.res] Example 1 (paragraph 1), work/spec/cxx-spec/dcl/dcl.ambig.res.md
    // needs: P1
    // status: unannotated

and every line the standard marks as an error ("// error", "ill-formed")
gets one of `// syntax-error` (the parser must report one on this line) or
`// semantic` (ill-formed for a reason the parser does not check: it must
accept the line) appended, replacing status: unannotated.  Edit the files in
work/spec/parse-examples, then --extract writes the table back; an edit that
changes the standard's own lines is refused.
"""
import argparse
import glob
import os
import re
import shutil
import sys

R = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import hostenv  # noqa: E402
SPEC = os.path.join(hostenv.SPEC, 'cxx-spec')
if not os.path.isfile(os.path.join(SPEC, 'README.md')):
    sys.exit(f'{os.path.basename(__file__)}: no {SPEC}; bench/fetch-testsuites.sh spec makes it')
OUT = os.path.join(hostenv.SPEC, 'parse-examples')
TABLE = os.path.join(R, 'src', 'test', 'cxx', 'parse', 'spec-annotations.tsv')


def subclause_path(label):
    found = glob.glob(os.path.join(SPEC, '*', label + '.md'))
    if not found:
        sys.exit(f'cxx-spec-examples: no subclause [{label}] in work/spec/cxx-spec')
    return found[0]


def examples(path):
    """(number, paragraph, code) for each code block inside an example"""
    text = open(path, encoding='utf-8').read()
    out = []
    paragraph = 0
    number = None
    in_example = False
    lines = text.split('\n')
    i = 0
    while i < len(lines):
        line = lines[i]
        m = re.match(r'^\*\*(\d+)\*\*', line)
        if m:
            paragraph = int(m.group(1))
        for m in re.finditer(r'\[\*Example(?: (\d+))?\*:|— \*end example\*\]', line):
            if m.group(0).startswith('[*Example'):
                in_example = True
                number = int(m.group(1) or 1)
            else:
                in_example = False
        if line.startswith('```cpp') and in_example:
            j = i + 1
            code = []
            while j < len(lines) and not lines[j].startswith('```'):
                code.append(lines[j])
                j += 1
            out.append((number, paragraph, '\n'.join(code)))
            i = j
        i += 1
    return out


# a statement the standard shows outside a function is put in one by hand,
# on the example's first (blank) line so that line numbers stay: these
# lines are not the standard's
WRAPPER = ('', 'void example() {', '}')

ERROR_COMMENT = re.compile(r'//.*\b(error|ill-formed)\b', re.I)


def render(label, path, number, paragraph, code, part):
    rel = 'work/spec/cxx-spec/' + os.path.relpath(path, SPEC).replace(os.sep, '/')
    name = f'Example {number}'
    if part:
        name += f', part {part}'
    head = [f'// [{label}] {name} (paragraph {paragraph}), {rel}',
            '// needs: (the step whose grammar parses it)']
    if any(ERROR_COMMENT.search(l) for l in code.split('\n')):
        head.append('// status: unannotated (mark each error line // syntax-error or // semantic)')
    else:
        head.append('// status: well-formed (as far as the example says)')
    return '\n'.join(head) + '\n\n' + code.rstrip() + '\n'


def rendered(label):
    """{name: text} of a subclause's examples, as the standard has them"""
    path = subclause_path(label)
    seen = {}
    out = {}
    for number, paragraph, code in examples(path):
        seen[number] = seen.get(number, 0) + 1
        part = seen[number]
        name = f'{number}.cpp'
        if part > 1:
            name = f'{number}.{part}.cpp'
        out[name] = render(label, path, number, paragraph, code, part if part > 1 else 0)
    return out


def read_table():
    """{FILE: [(line, op, text)]}, in the table's order"""
    table = {}
    for n, line in enumerate(open(TABLE, encoding='utf-8').read().split('\n'), 1):
        if not line or line.startswith('#'):
            continue
        f = line.split('\t', 3)
        if len(f) != 4 or f[2] not in ('needs', 'status', 'append', 'insert', 'blank'):
            sys.exit(f'{os.path.relpath(TABLE, R)}:{n}: not FILE<tab>LINE<tab>OP<tab>TEXT')
        table.setdefault(f[0], []).append((int(f[1]), f[2], f[3]))
    return table


def apply(base, edits, where):
    """base (the rendered example) with the table's edits"""
    lines = base.split('\n')
    before = {}
    for line, op, text in edits:
        if op == 'needs':
            lines[1] = '// needs: ' + text
        elif op == 'status':
            lines[2] = '// status: ' + text
        elif op == 'append':
            lines[line - 1] += text
        elif op == 'blank':
            if lines[line - 1].strip():
                sys.exit(f'{where}: line {line} is not blank in the standard\'s example')
            lines[line - 1] = text
        else:
            before.setdefault(line, []).append(text)
    out = []
    for i, line in enumerate(lines, 1):
        out += before.get(i, []) + [line]
    return '\n'.join(out)


def diff(base, mine, where):
    """the table's edits that turn base into mine; exits on an edit of the
    standard's own lines"""
    a, b = base.split('\n'), mine.split('\n')
    edits = []
    if b[1].startswith('// needs: '):  # always: it lists the file
        edits.append((2, 'needs', b[1][len('// needs: '):]))
    if b[2].startswith('// status: ') and b[2] != a[2]:
        edits.append((3, 'status', b[2][len('// status: '):]))
    if a[0] != b[0] or len(b) < 3 or not b[1].startswith('// needs: ') or not b[2].startswith('// status: '):
        sys.exit(f'{where}: the first three lines are not the header')
    # the standard's lines in order: each is mine or mine with a suffix; a
    # blank one may hold a line of ours; any other line of mine is inserted
    j = 3
    for i in range(3, len(a)):
        x = a[i]
        if i == len(a) - 1:  # the final newline's empty string
            while j < len(b) - 1:
                edits.append((i + 1, 'insert', b[j]))
                j += 1
            if b[j:] != ['']:
                sys.exit(f'{where}: does not end in a newline')
            break
        if not x.strip():
            if j < len(b) and b[j] != x:
                edits.append((i + 1, 'blank', b[j]))
            j += 1
            continue
        while j < len(b) and not b[j].startswith(x):
            edits.append((i + 1, 'insert', b[j]))
            j += 1
        if j == len(b):
            sys.exit(f'{where}: the standard\'s line {x!r} is missing')
        if b[j] != x:
            edits.append((i + 1, 'append', b[j][len(x):]))
        j += 1
    return edits


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--check', action='store_true')
    ap.add_argument('--extract', action='store_true')
    ap.add_argument('--add', nargs='+', metavar='LABEL')
    ap.add_argument('--list', nargs='?', const='')
    a = ap.parse_args()
    if a.list is not None:
        total = 0
        for path in sorted(glob.glob(os.path.join(SPEC, a.list or '*', '*.md'))):
            if os.path.relpath(path, SPEC).startswith(('gram', 'lib')):
                continue
            n = len(examples(path))
            if n:
                total += n
                print(f'{n:4} {os.path.basename(path)[:-3]}')
        print(f'{total:4} code blocks in examples')
        return 0
    table = read_table()
    cache = {}

    def base(name):
        label = name.split('/')[0]
        if label not in cache:
            cache[label] = rendered(label)
        if name.split('/')[1] not in cache[label]:
            sys.exit(f'{os.path.relpath(TABLE, R)}: {name} is no example of [{label}]')
        return cache[label][name.split('/')[1]]

    if a.add:
        for label in a.add:
            for name, text in rendered(label).items():
                key = f'{label}/{name}'
                if key not in table:
                    table[key] = [(2, 'needs', '(the step whose grammar parses it)'),
                                  (3, 'status', text.split('\n')[2][len('// status: '):])]
                    print(key)
        write_table(table)
        a.extract = False
    if a.extract:
        new = {}
        for path in sorted(glob.glob(os.path.join(OUT, '*', '*.cpp'))):
            key = os.path.relpath(path, OUT).replace(os.sep, '/')
            new[key] = diff(base(key), open(path, encoding='utf-8').read(), path)
        write_table(new)
        print(f'{os.path.relpath(TABLE, R)}: {len(new)} files')
        return 0
    status = 0
    if not a.check:
        shutil.rmtree(OUT, ignore_errors=True)
    for key, edits in table.items():
        text = apply(base(key), edits, key)
        target = os.path.join(OUT, key)
        if a.check:
            if not os.path.exists(target) or open(target, encoding='utf-8').read() != text:
                print(f'{target}: not what the table and the standard give')
                status = 1
            continue
        os.makedirs(os.path.dirname(target), exist_ok=True)
        with open(target, 'w', encoding='utf-8') as f:
            f.write(text)
    if not a.check:
        print(f'cxx-spec-examples: {len(table)} files -> {OUT}')
    return status


def write_table(table):
    with open(TABLE, 'w', encoding='utf-8') as f:
        f.write('# The standard\'s examples as parser tests: our edits of each, applied by\n'
                '# bench/cxx-spec-examples.py to the text work/spec/cxx-spec gives.\n'
                '# FILE\tLINE\tOP\tTEXT (OP: needs, status, append, insert, blank)\n')
        for key in sorted(table, key=lambda k: (k.split('/')[0], [int(x) for x in k.split('/')[1][:-4].split('.')])):
            for line, op, text in table[key]:
                f.write(f'{key}\t{line}\t{op}\t{text}\n')


if __name__ == '__main__':
    sys.exit(main())

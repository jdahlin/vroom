#!/usr/bin/env python3
"""rename-definitions.py FILE...: rename the enumerators of
bench/type-names.baseline that FILE defines, at their definitions and at every
`Enum::name` in src/ (generators too); rename-fixup.py then renames the other
uses the compiler reports.  An enum whose name is spelled by more than one
definition is left alone."""
import collections
import pathlib
import re
import sys

ENUM = re.compile(r'\benum\s+(?:class\s+|struct\s+)?(?:\[\[\w+\]\]\s*)?(\w+)[^;{()=]*\{[^{}]*\}')
ITEM = re.compile(r'((?:^|[{,])(?:\s|/\*.*?\*/|//[^\n]*\n|^[ \t]*#[^\n]*\n)*)([A-Za-z_]\w*)', re.S | re.M)
SPECIAL = {'u': 'Utf16'}  # u and U are two prefixes


def camel(s):
    if s in SPECIAL:
        return SPECIAL[s]
    return ''.join(w[:1].upper() + w[1:].lower() for w in s.split('_') if w)


listed = [line.split() for line in open('bench/type-names.baseline')]
sources = [p for p in pathlib.Path('src').rglob('*')
           if p.suffix in ('.cpp', '.h', '.inc', '.py') and 'test' not in p.parts and 'refactor' not in p.parts]
defined = collections.Counter(n for p in sources if p.suffix != '.py' for n in ENUM.findall(p.read_text(errors='replace')))
pairs = {}
for path in sys.argv[1:]:
    names = {n for f, n in listed if f == path}

    def body(m):
        enum = m.group(1)
        head, brace, rest = m.group(0).partition('{')

        def one(e):
            name = e.group(2)
            if name not in names:
                return e.group(0)
            if defined[enum] != 1:
                print('left: ambiguous', enum, name)
                return e.group(0)
            pairs[enum, name] = camel(name)
            return e.group(1) + camel(name)

        return head + brace + ITEM.sub(one, brace + rest)[1:]

    p = pathlib.Path(path)
    p.write_text(ENUM.sub(body, p.read_text()))
if pairs:
    use = re.compile(r'\b(%s)::(\w+)\b' % '|'.join(sorted({e for e, _ in pairs})))
    for p in sources:
        old = p.read_text(errors='replace')
        new = use.sub(lambda m: m.group(1) + '::' + pairs.get((m.group(1), m.group(2)), m.group(2)), old)
        if new != old:
            p.write_text(new)
print(len(pairs), 'enumerators')

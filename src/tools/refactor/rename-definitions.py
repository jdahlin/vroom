#!/usr/bin/env python3
"""rename-definitions.py FILE...: rename, in FILE, the enumerators of
bench/type-names.baseline at their definitions; rename-fixup.py then renames
the uses the compiler reports."""
import re
import sys


def camel(s):
    return ''.join(w[:1].upper() + w[1:].lower() for w in s.split('_') if w)


listed = [line.split() for line in open('bench/type-names.baseline')]
for path in sys.argv[1:]:
    names = {n for f, n in listed if f == path}
    code = open(path).read()

    def body(m):
        return re.sub(r'(?m)(^\s*|[{,]\s*)([A-Za-z_]\w*)(?=\s*(?:[,=}]|$))',
                      lambda e: e.group(1) + (camel(e.group(2)) if e.group(2) in names else e.group(2)),
                      m.group(0))

    open(path, 'w').write(re.sub(r'\benum\b[^;{()=]*\{[^{}]*\}', body, code))

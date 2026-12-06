#!/usr/bin/env python3
"""rename-tokens.py OLD=NEW...: rename every identifier token OLD of src/ (not
in test/, headers/, runtime/), outside comments, strings and std::.  For the
names the binding-based rename cannot reach; the build checks the result."""
import pathlib
import re
import sys

names = dict(a.split('=') for a in sys.argv[1:])
TOKEN = re.compile(r'(//[^\n]*|/\*.*?\*/|"(?:\\.|[^"\\\n])*"|\'(?:\\.|[^\'\\\n])+\'|#[ \t]*include[^\n]*|std::\w+)'
                   r'|\b(%s)\b' % '|'.join(names), re.S)
for p in pathlib.Path('src').rglob('*'):
    if p.suffix in ('.cpp', '.h', '.inc') and not {'test', 'headers', 'runtime'} & set(p.parts):
        old = p.read_text(errors='surrogateescape')
        new = TOKEN.sub(lambda m: m.group(1) or names[m.group(2)], old)
        if new != old:
            p.write_text(new, errors='surrogateescape')

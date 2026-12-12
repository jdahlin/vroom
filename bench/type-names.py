#!/usr/bin/env python3
"""type-names.py: types and enumerators are CamelCase (doc/PLAN-cxx-style.md
2.1), checked on the text, so it needs no build and sees headers.

  bench/type-names.py [--bless] [FILE...]

FILE: the files to check (the pre-commit hook passes the staged ones);
default every C++ source of src/ but test/, headers/ and runtime/.  The names
that are not CamelCase today are listed in bench/type-names.baseline, one
`file name` per line: none may be added.  --bless rewrites the list (all
files).
"""
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BASELINE = os.path.join(ROOT, 'bench', 'type-names.baseline')
SKIPPED = ('src/test/', 'src/headers/', 'src/runtime/')
NOT_CODE = re.compile(r'//[^\n]*|/\*.*?\*/|"(?:\\.|[^"\\\n])*"|\'(?:\\.|[^\'\\\n])+\'|^[ \t]*#(?:\\\n|[^\n])*',
                      re.S | re.M)
DEFINITION = re.compile(r'\b(?:struct|class|union|enum(?:\s+(?:class|struct))?)\s+(?:\[\[[^\]]*\]\]\s*)?'
                        r'(\w+)\s*(?:final\s*)?(?::(?!:)[^;{()=]*)?\{')
ALIAS = re.compile(r'\busing\s+(\w+)\s*=')
ENUM_BODY = re.compile(r'\benum\b[^;{()=]*\{([^{}]*)\}')
CAMEL = re.compile(r'[A-Z][A-Za-z0-9]*')
# names the language or the library looks up by their spelling
PROTOCOL = {'difference_type', 'iterator_concept', 'value_type', 'native_handle_type', 'type_'}
# (port/thread.h is std::thread's interface)
PROTOCOL_OF = {'src/include/host-windows/host/posix.h': {'ssize_t'},  # POSIX's own name
               'src/include/port/thread.h': {'thread', 'type', 'decay'},
               # (`using type =`: a trait's)
               'src/include/frontend/cplusplus/sema.h': {'type'}}


def camel(name):
    if not CAMEL.fullmatch(name):
        return False
    # FOO is not CamelCase; a single letter, or one with digits (A64), is
    return not (len(name) > 1 and name.isalpha() and name.isupper())


def enumerators(body):
    """the names of an enumerator-list: the first word after each top comma"""
    depth, start = 0, 0
    for i, c in enumerate(body + ','):
        if c in '([':
            depth += 1
        elif c in ')]':
            depth -= 1
        elif c == ',' and not depth:
            m = re.match(r'\s*([A-Za-z_]\w*)\s*(?:$|=|\[)', body[start:i])
            if m:
                yield m.group(1)
            start = i + 1


def names_of(path):
    with open(os.path.join(ROOT, path), errors='replace') as f:
        code = NOT_CODE.sub(' ', f.read())
    found = set()
    for pattern in (DEFINITION, ALIAS):
        found.update(n for n in pattern.findall(code) if not camel(n))
    for body in ENUM_BODY.findall(code):
        found.update(n for n in enumerators(body) if not camel(n))
    return found - PROTOCOL - PROTOCOL_OF.get(path, set())


def checked(path):
    return path.startswith('src/') and path.endswith(('.cpp', '.h')) and not path.startswith(SKIPPED)


def every_file():
    for directory, _, files in os.walk(os.path.join(ROOT, 'src')):
        for name in files:
            path = os.path.relpath(os.path.join(directory, name), ROOT)
            if checked(path):
                yield path


def main():
    arguments = sys.argv[1:]
    bless = '--bless' in arguments
    files = [os.path.relpath(os.path.abspath(a), ROOT) for a in arguments if a != '--bless']
    if bless or not files:
        files = list(every_file())
    found = {(f, n) for f in files if checked(f) and os.path.exists(os.path.join(ROOT, f)) for n in names_of(f)}
    if bless:
        with open(BASELINE, 'w') as f:
            f.writelines(f'{path} {name}\n' for path, name in sorted(found))
        print(f'type-names: {len(found)} names listed')
        return 0
    with open(BASELINE) as f:
        known = {tuple(line.split()) for line in f}
    new = sorted(found - known)
    for path, name in new:
        print(f'{path}: {name}: a type or enumerator is CamelCase (FooBar, Foo::BazBoz)')
    print(f'type-names: {len(found)} not CamelCase, {len(new)} new')
    return 1 if new else 0


if __name__ == '__main__':
    sys.exit(main())

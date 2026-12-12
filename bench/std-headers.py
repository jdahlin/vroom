#!/usr/bin/env python3
"""The C++ standard library headers vcc's sources may include.

vcc allows the part of the C++ library that is header-only, does not
allocate, does not throw, gives the same result with libc++ and libstdc++
and that vcc's own C++ front end compiles (doc/RESEARCH-std-freestanding.md).
Every other C++ library header is an error: an `#include <name>` whose name
has no `.` is a C++ library header (C headers are included as `<name.h>`).

  bench/std-headers.py            exit 1 on a header outside ALLOWED
  bench/std-headers.py --list     print each C++ library include in src/

It also checks the compiler builtins that are expressions of their own, not
calls (__builtin_offsetof, __builtin_bit_cast, __builtin_LINE, ...): clang-query
has no matcher for them, so .clang-tidy's custom-no-raw-builtin, which covers
the call forms, cannot see them.  Outside the wrapper header each is an error
naming the standard spelling to use instead.

Needs only the checkout; well under a second.
"""
import argparse
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))

# header -> what it is for; doc/RESEARCH-std-freestanding.md has the reasons
# and the rules of use (std::sort with a comparator, std::atomic only of a
# lock-free size, no std::stable_sort)
ALLOWED = {
    'utility': 'std::move, std::forward, std::exchange, std::swap',
    'bit': 'std::countr_zero, std::countl_zero, std::popcount, std::bit_cast',
    'type_traits': 'traits for templates and static_assert',
    'concepts': 'constraints on templates',
    'limits': 'std::numeric_limits in templates',
    'initializer_list': 'the language support of braced lists',
    'cstdint': 'fixed-width integer types',
    'cstddef': 'size_t, std::byte, offsetof',
    'array': 'fixed-size arrays with a size',
    'algorithm': 'std::sort with a comparator, std::min/max/clamp, searches',
    'atomic': 'std::atomic and std::atomic_ref of lock-free sizes',
    'optional': 'std::optional: a value or nothing, in place; *, has_value, value_or (value() aborts under -fno-exceptions)',
    'source_location': 'std::source_location: the calling line as a default argument',
}

# directories whose files are not part of vcc: test inputs, the compiled
# program's headers and run-time library, and the host-only developer tools
# that link clang (the .td reader, vcc-rewrite; never linked into vcc), and
# vbuild, the build runner: a host program of its own that links the compiler
# in; no vcc tool links vbuild's files
EXEMPT = (
    'src/test/',
    'src/headers/',
    'src/runtime/',
    'src/tools/clang-builtins/',
    'src/tools/refactor/',
    'src/bin/vbuild/',
)

# names that stay banned even though their header is reachable through an
# allowed one (<algorithm> brings the iterator concepts): streams and
# allocation
BANNED = re.compile(r'std::(?:istream_iterator|ostream_iterator|'
                    r'istreambuf_iterator|ostreambuf_iterator|'
                    r'back_insert_iterator|front_insert_iterator|insert_iterator|'
                    r'back_inserter|front_inserter|inserter)\b')
# builtins that are expressions of their own, not calls -> what to write
EXPRESSION_BUILTINS = {
    'offsetof': 'offsetof from <stddef.h>',
    'va_arg': 'va_arg from <stdarg.h>',
    'bit_cast': 'std::bit_cast',
    'shufflevector': 'a named wrapper',
    'FILE': 'std::source_location',
    'FILE_NAME': 'std::source_location',
    'LINE': 'std::source_location',
    'COLUMN': 'std::source_location',
    'FUNCTION': 'port::caller_function (port/cpu.h)',
    'FUNCSIG': 'std::source_location',
    'source_location': 'std::source_location',
}
BUILTIN_WRAPPERS = ('src/include/port/cpu.h', 'src/include/host-posix/host/cpu.h', 'src/include/host-windows/host/cpu.h')
# a comment or a string or character literal (skipped), or such a builtin
BUILTIN_USE = re.compile(
    r'//[^\n]*|/\*.*?\*/|"(?:\\.|[^"\\\n])*"|' r"'(?:\\.|[^'\\\n])*'|"
    r'\b__builtin_(' + '|'.join(EXPRESSION_BUILTINS) + r')\s*\(', re.S)
INCLUDE = re.compile(r'^\s*#\s*include\s*<([^>.]+)>', re.M)
SUFFIXES = ('.c', '.cpp', '.h', '.hpp', '.inc')


BAD_NAMES = []


def includes():
    src = os.path.join(ROOT, 'src')
    for d, dirs, files in os.walk(src):
        dirs.sort()
        rel_d = os.path.relpath(d, ROOT) + '/'
        if rel_d.startswith(EXEMPT):
            dirs[:] = []
            continue
        for f in sorted(files):
            if not f.endswith(SUFFIXES):
                continue
            path = os.path.join(d, f)
            with open(path, encoding='utf-8', errors='replace') as fh:
                text = fh.read()
            for m in BANNED.finditer(text):
                line = text.count('\n', 0, m.start()) + 1
                print(f'{os.path.relpath(path, ROOT)}:{line}: {m.group(0)} '
                      'streams or allocates (doc/RESEARCH-std-freestanding.md)',
                      file=sys.stderr)
                BAD_NAMES.append(1)
            if os.path.relpath(path, ROOT) not in BUILTIN_WRAPPERS:
                for m in BUILTIN_USE.finditer(text):
                    if not m.group(1):
                        continue
                    line = text.count('\n', 0, m.start()) + 1
                    print(f'{os.path.relpath(path, ROOT)}:{line}: '
                          f'__builtin_{m.group(1)}: use '
                          f'{EXPRESSION_BUILTINS[m.group(1)]} (.clang-tidy\'s '
                          'custom-no-raw-builtin covers the call forms)',
                          file=sys.stderr)
                    BAD_NAMES.append(1)
            for m in INCLUDE.finditer(text):
                line = text.count('\n', 0, m.start()) + 1
                yield os.path.relpath(path, ROOT), line, m.group(1).strip()


def main():
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--list', action='store_true')
    a = ap.parse_args()
    bad = 0
    for rel, line, name in includes():
        if a.list:
            print(f'{rel}:{line}: <{name}>')
        if name not in ALLOWED:
            print(f'{rel}:{line}: <{name}> is not an allowed C++ library header '
                  '(bench/std-headers.py ALLOWED, doc/RESEARCH-std-freestanding.md)',
                  file=sys.stderr)
            bad += 1
    return 1 if bad or BAD_NAMES else 0


if __name__ == '__main__':
    sys.exit(main())

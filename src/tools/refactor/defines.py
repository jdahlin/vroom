#!/usr/bin/env python3
"""defines.py: `#define NAME 42` to `constexpr auto NAME = 42;` (PLAN-cxx-style C7).

  src/tools/refactor/defines.py [--dry-run]

An object-like macro is converted only when the constant does everything the
macro did: its value is an expression of literals (so `auto` has the same
type), it is defined once and never #undef'd, the preprocessor never reads
it (#if, #ifdef, defined, another macro's # or ## operand), no assembly or C
file (headers/, runtime/, test/) names it, and the #define is at file scope.
In a header the constant is `inline constexpr`.  The name is unchanged: a
later rename can give it the style's case.
"""
import os
import re
import sys

SRC = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
SKIP = ('headers/', 'runtime/', 'test/', 'tools/', 'contrib/')

LITERAL = r"(?:0[xX][0-9a-fA-F']+|0[bB][01']+|\d[\d']*)(?:[uU](?:ll|LL|[lL])?|(?:ll|LL|[lL])[uU]?)?"
VALUE = re.compile(rf"^[\s()+\-*/%<>|&^~]*(?:{LITERAL}[\s()+\-*/%<>|&^~]*)+$")
DEFINE = re.compile(r'^[ \t]*#[ \t]*define[ \t]+(\w+)(?![\w(])[ \t]+(.*?)[ \t]*(/\*.*?\*/[ \t]*|//.*)?$')
COMMENT = re.compile(r'/\*.*?\*/|//[^\n]*', re.S)


def sources():
    for dirpath, _, files in os.walk(SRC):
        for name in files:
            if name.endswith(('.cpp', '.h', '.inc', '.c', '.S', '.s')):
                path = os.path.join(dirpath, name)
                with open(path, errors='surrogateescape') as f:
                    yield os.path.relpath(path, SRC), f.read()


def logical_lines(text):
    """(first physical line index, the line with its continuations joined)"""
    lines = text.split('\n')
    i = 0
    while i < len(lines):
        start, line = i, lines[i]
        while line.endswith('\\') and i + 1 < len(lines):
            i += 1
            line = line[:-1] + ' ' + lines[i]
        yield start, line
        i += 1


def brace_depths(text):
    """Per line: how many braces other than a namespace's or a linkage
    block's are open before it."""
    code = COMMENT.sub(lambda m: '\n' * m[0].count('\n'), text)
    code = re.sub(r'"(?:\\.|[^"\\\n])*"|\'(?:\\.|[^\'\\\n])*\'', '""', code)
    stack, depths, last = [], [], ''
    for line in code.split('\n'):
        depths.append(sum(1 for outer in stack if not outer))
        if line.lstrip().startswith('#'):
            continue
        for token in re.findall(r'[{}]|[^{}]+', line):
            if token == '{':
                stack.append(bool(re.search(r'\bnamespace\b[\s\w:]*$|extern\s*""\s*$', last)))
            elif token == '}':
                if stack:
                    stack.pop()
            if token.strip():
                last = token
    return depths


def escapes(name, rel, files):
    """A macro is global; a constant lives where it is declared.  True when the
    #define is in a file with a namespace and some file that lacks that
    namespace names it."""
    spaces = re.findall(r'^namespace (\w+)', files[rel], re.M)
    if not spaces:
        return False
    word = re.compile(rf'(?<![\w:]){name}\b')
    for other, text in files.items():
        if other != rel and not other.startswith(SKIP) and word.search(text):
            if not any(re.search(rf'^namespace {ns}\b', text, re.M) for ns in spaces):
                return True
    return False


def main():
    dry = '--dry-run' in sys.argv
    files = dict(sources())
    candidates, defined, banned = {}, {}, set()
    pasting = set()  # function-like macros with a # or ## operator
    for rel, text in files.items():
        for _, line in logical_lines(text):
            s = line.lstrip()
            if not s.startswith('#'):
                continue
            body = COMMENT.sub(' ', s[1:].lstrip())
            if re.match(r'(if|ifdef|ifndef|elif|undef)\b', body):
                banned |= set(re.findall(r'\w+', body))
            m = re.match(r'define\s+(\w+)(\()?', body)
            if m:
                defined[m[1]] = defined.get(m[1], 0) + 1
                if m[2] and '#' in body:
                    pasting.add(m[1])
                if '#' in body[m.end():]:
                    banned |= set(re.findall(r'\w+', body[m.end():]))
        if rel.startswith(SKIP) or rel.endswith(('.S', '.s', '.c')):
            banned |= set(re.findall(r'\w+', text))
    # a name given to a stringizing or pasting macro would be spelled, not valued
    if pasting:
        call = re.compile(r'\b(?:' + '|'.join(sorted(pasting)) + r')\s*\(([^;{}]*)\)')
        for text in files.values():
            for args in call.findall(text):
                banned |= set(re.findall(r'\w+', args))
    for rel, text in files.items():
        # codegen/walk/ is compiled twice into one TU (walk/prefix.h): a macro
        # may be defined twice, a constant may not
        if rel.startswith(SKIP) or rel.startswith('codegen/walk/') or not rel.endswith(('.cpp', '.h')):
            continue
        depths = None
        lines = text.split('\n')
        for i, line in enumerate(lines):
            m = DEFINE.match(line)
            if not m or line.endswith('\\') or not VALUE.match(m[2]):
                continue
            if depths is None:
                depths = brace_depths(text)
            if i < len(depths) and depths[i] == 0:
                candidates[m[1]] = (rel, i, m[2], (m[3] or '').strip())
    # a header an assembly file includes stays preprocessor-only
    assembly = {os.path.normpath(os.path.join(os.path.dirname(rel), inc))
                for rel, text in files.items() if rel.endswith(('.S', '.s'))
                for inc in re.findall(r'^\s*#\s*include\s*"([^"]+)"', text, re.M)}
    chosen = {n: c for n, c in candidates.items()
              if defined.get(n) == 1 and n not in banned and c[0] not in assembly and not escapes(n, c[0], files)}
    by_file = {}
    for name, (rel, i, value, comment) in chosen.items():
        by_file.setdefault(rel, []).append((i, name, value, comment))
    for rel, items in by_file.items():
        lines = files[rel].split('\n')
        for i, name, value, comment in items:
            keyword = 'constexpr auto'
            if rel.endswith('.h'):
                keyword = 'inline constexpr auto'
            while value.startswith('(') and value.endswith(')') and value[1:-1].count('(') == value[1:-1].count(')') \
                    and not re.search(r'^[^(]*\)', value[1:-1]):
                value = value[1:-1].strip()
            new = f'{keyword} {name} = {value};'
            if comment:
                new += ' ' + comment
            lines[i] = new
        if not dry:
            with open(os.path.join(SRC, rel), 'w', errors='surrogateescape') as f:
                f.write('\n'.join(lines))
    print(f'defines.py: {len(chosen)} of {len(candidates)} constants in {len(by_file)} files', file=sys.stderr)


if __name__ == '__main__':
    main()

#!/usr/bin/env python3
"""auto-sizeof.py: repair modernize-use-auto's rewrite of
`T *x = static_cast<T *>(malloc(sizeof *x))`, which becomes
`auto *x = static_cast<T *>(malloc(sizeof *x))` and cannot compile (x appears
in its own deduced initializer): the sizeof names T instead.

  auto-sizeof.py   (edits the files `git diff` lists, in place)
"""
import re, subprocess

# the declaration up to its ';' (clang-format has not joined its lines yet)
DECL = re.compile(r'(?:auto |,\s*)\*+(?P<v>\w+)\s*=\s*static_cast<(?P<t>[^<>;*]+?) (?P<stars>\*+)>\((?P<init>[^;]*);')


def fix_decl(m):
    # *x has the cast's type less one '*'
    v, t = m['v'], m['t'] + m['stars'][1:]
    # a later declarator of the same declaration (`auto *a = ..., *b = ...;`)
    init = DECL.sub(fix_decl, m['init'] + ';')[:-1]
    init = re.sub(rf'sizeof\s*\(\s*\*{v}\s*\)|sizeof\s*\*{v}\b', f'sizeof({t})', init)
    return m.group(0)[:m.start('init') - m.start()] + init + ';'


# modernize-use-integer-sign-comparison inside a macro's argument leaves
# `std::cmp_less(a) < b`: made `std::cmp_less(a, b)`
CMP = re.compile(r'std::cmp_(?P<name>less_equal|greater_equal|less|greater|equal|not_equal)'
                 r'\((?P<a>[^(),]*)\)\s*(?P<op><=|>=|==|!=|<|>)\s*')
OPS = {'less': '<', 'greater': '>', 'less_equal': '<=', 'greater_equal': '>=', 'equal': '==', 'not_equal': '!='}


def fix_cmp(text):
    out, pos = [], 0
    for m in CMP.finditer(text):
        if OPS[m['name']] != m['op'] or m.start() < pos:
            continue
        depth, i = 0, m.end()
        while i < len(text):  # the right operand: up to a ')', ',' or ';' at depth 0
            c = text[i]
            if c in '([{':
                depth += 1
            elif c in ')]};,':
                if depth == 0:
                    break
                if c in ')]}':
                    depth -= 1
            i += 1
        out.append(text[pos:m.start()] + f"std::cmp_{m['name']}({m['a'].strip()}, {text[m.end():i].strip()})")
        pos = i
    return ''.join(out) + text[pos:]


def fix(text):
    return fix_cmp(DECL.sub(fix_decl, text))


def main():
    files = subprocess.run(['git', 'diff', '--name-only'], capture_output=True, text=True, check=True).stdout.split()
    top = subprocess.run(['git', 'rev-parse', '--show-toplevel'], capture_output=True, text=True, check=True).stdout.strip()
    for name in [f for f in files if f.endswith((".cpp", ".h", ".inc"))]:
        path = f'{top}/{name}'
        with open(path) as f:
            text = f.read()
        new = fix(text)
        if new != text:
            with open(path, 'w') as f:
                f.write(new)
            print(f'auto-sizeof: {name}')


main()

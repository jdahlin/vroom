#!/usr/bin/env python3
"""walker-template.py FILE...: the walker's functions as templates over their target
(doc/PLAN-walker-template.md, T2-T4).

While codegen/walk/*.cpp is compiled twice (prefix.h), each function of FILE
becomes a template where it is, so no type or table has to move:

  - `walk_f` is defined as `template <class Target> static ... walk_f_t(...)`,
    prefix.h renaming it per instantiation like any walker function;
  - every use of a converted function inside the walker is `walk_f_t<Target>`,
    and `WALK_LOWER(op)` is `Target::op`;
  - walk/templates.h declares all the templates (the recursion among them);
  - a function other code names keeps `walk_f` as a wrapper that
    instantiates the template for this instantiation's target;
  - walk/target.h gets an entry for every lowering operation used.

Run src/tools/gen-walkprefix.py afterwards.
"""
import glob
import os
import re
import sys

SRC = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
WALK = f'{SRC}/codegen/walk'
DEF = re.compile(r'^((?:(?:VPRIV|static|__attribute__\(\(\w+\)\))\s+)+)((?:[^();={}#]|\n)*?)\b(walk_\w+)\s*\(', re.M)
SKIP = re.compile(r'("(?:\\.|[^"\\\n])*"|\'(?:\\.|[^\'\\\n])*\'|/\*.*?\*/|//[^\n]*)', re.S)


def read(path):
    with open(path) as f:
        return f.read()


def write(path, text):
    with open(path, 'w') as f:
        f.write(text)


def closing(text, i):
    """The index after the parenthesis that closes the one before i."""
    depth = 1
    while depth:
        depth += (text[i] == '(') - (text[i] == ')')
        i += 1
    return i


def definitions(text):
    """(match, end of parameters, is a definition) for every walk_ function head."""
    for m in DEF.finditer(text):
        end = closing(text, m.end())
        after = SKIP.sub(' ', text[end:end + 400]).lstrip()
        if after.startswith(('{', ';')):
            yield m, end, after.startswith('{')


def code_only(text, change):
    parts = SKIP.split(text)
    for i in range(0, len(parts), 2):
        parts[i] = change(parts[i])
    return ''.join(parts)


def argument_names(params):
    params = SKIP.sub(' ', params).strip()
    if params in ('', 'void'):
        return []
    names, depth, current = [], 0, ''
    for c in params + ',':
        if c in '([':
            depth += 1
        elif c in ')]':
            depth -= 1
        if c == ',' and not depth:
            m = re.search(r'\(\s*\*\s*(\w+)\s*\)', current) or re.search(r'(\w+)\s*(?:\[[^\]]*\]\s*)*$', current)
            names.append(m[1])
            current = ''
        else:
            current += c
    return names


def main():
    files = [os.path.abspath(f) for f in sys.argv[1:]]
    if not files:
        sys.exit(__doc__)
    heads = {}  # name: (qualifiers, return type, parameters, file)
    for path in files:
        text = read(path)
        for m, end, is_definition in definitions(text):
            if is_definition:
                heads[m[3]] = (m[1], ' '.join(m[2].split()), text[m.end():end - 1], path)
    names = set(heads)
    use = re.compile(r'\b(' + '|'.join(sorted(names, key=len, reverse=True)) + r')\b')
    # what is named outside the converted files needs a wrapper
    outside = set()
    for path in glob.glob(f'{SRC}/**/*.[ch]*', recursive=True):
        base = os.path.basename(path)
        if path in files or base in ('prefix.h', 'unprefix.h', 'templates.h') or '/test/' in path:
            continue
        text = SKIP.sub(' ', read(path))
        if base == 'proto.h':
            continue  # prototypes only: they do not need a wrapper by themselves
        outside |= set(use.findall(text))
    # a template another walker file calls is not static, and the file that
    # defines it instantiates it (the file-by-file build links them)
    shared = {name for name, (_, _, _, where) in heads.items()
              if any(re.search(rf'\b{name}\b', SKIP.sub(' ', read(other))) for other in files if other != where)}
    operations = set()
    for path in files:
        text = read(path)
        # the file's own prototypes: templates.h declares everything
        for m, end, is_definition in reversed(list(definitions(text))):
            if not is_definition and m[3] in names:
                j = text.index(';', end) + 1
                text = text[:m.start()] + text[j:].lstrip('\n')
        # definitions: a marker keeps their names from the use rewrite
        for m, end, is_definition in reversed(list(definitions(text))):
            if is_definition:
                qualifiers = m[1].replace('VPRIV', 'static')
                if m[3] in shared:
                    qualifiers = qualifiers.replace('static ', '')
                elif 'static' not in qualifiers:
                    qualifiers += 'static '
                text = (text[:m.start()] + 'template <class Target>\n' + qualifiers + m[2] + '\x01' + m[3] + '_t(' +
                        text[m.end():])

        # a lowering's prototype written in the file stays as it is
        text = re.sub(r'^(VPRIV [^;{]*?)WALK_LOWER\((\w+)\)', r'\1WALK_PROTOTYPE(\2)', text, flags=re.M)

        def change(code):
            operations.update(re.findall(r'\bWALK_LOWER\((\w+)\)', code))
            code = re.sub(r'\bWALK_LOWER\((\w+)\)', r'Target::op_\1', code)
            return re.sub(r'(?<!\x01)\b(' + '|'.join(sorted(names, key=len, reverse=True)) + r')\b', r'\1_t<Target>', code)

        text = code_only(text, change).replace('\x01', '').replace('WALK_PROTOTYPE(', 'WALK_LOWER(')
        wrappers = []
        for name, (qualifiers, result, params, where) in heads.items():
            if where != path or name not in outside and not re.search(rf'\b{name}\s*\(', read(f'{WALK}/proto.h')):
                continue
            if name not in outside and 'static' in qualifiers:
                continue
            args = ', '.join(argument_names(params))
            linkage = 'static' if 'static' in qualifiers else 'VPRIV'
            linkage += ' __attribute__((unused))'  # after VPRIV: gen-walkprefix.py reads the line
            wrappers.append(f'{linkage} {result} {name}({params})\n{{\n'
                            f'    return {name}_t<WALK_LOWER(walk_target)>({args});\n}}\n')
        if '#include "templates.h"' not in text:
            text = text.replace('#include "walk.h"\n', '#include "walk.h"\n#include "templates.h"\n', 1)
        instances = [f'template {result} {name}_t<WALK_LOWER(walk_target)>({params});'
                     for name, (_, result, params, where) in sorted(heads.items()) if where == path and name in shared]
        if instances:
            text = text.rstrip('\n') + '\n\n/* for the walker files compiled on their own (the second instantiation is\n' \
                '   one TU, codegen/vir/walker-instance.cpp) */\n#ifndef WALK_PREFIX\n' + '\n'.join(instances) + \
                '\n#endif\n'
        if wrappers:
            text = text.rstrip('\n') + '\n\n/* what code outside the walker calls: this instantiation\'s target */\n' + \
                '\n'.join(wrappers)
        write(path, text)
    declarations = []
    for name, (qualifiers, result, params, where) in sorted(heads.items()):
        linkage = 'static '
        if name in shared:
            linkage = ''
        declarations.append(f'template <class Target>\n{linkage}{result} {name}_t({params});')
    write(f'{WALK}/templates.h',
          '/* Generated by src/tools/walker-template.py: the walker\'s templates, declared for the\n'
          ' * recursion among them.  No include guard: each instantiation declares its own. */\n' +
          '\n'.join(declarations) + '\n')
    # the target's operations: op_NAME, since some names are keywords or macros
    target = read(f'{WALK}/target.h')
    target = re.sub(r'static constexpr auto (\w+) = &WALK_LOWER\(\1\);', r'static constexpr auto op_\1 = &WALK_LOWER(\1);',
                    target)
    have = set(re.findall(r'static constexpr auto op_(\w+) =', target))
    vir_only = set(re.findall(r'^VPRIV [^;{]*?WALK_LOWER\((\w+)\)',
                              ''.join(re.findall(r'^#ifdef WALK_PREFIX\n(.*?)^#endif', read(f'{WALK}/proto.h'),
                                                 re.M | re.S)), re.M))
    more = ''
    for o in sorted(operations - have):
        line = f'    static constexpr auto op_{o} = &WALK_LOWER({o});\n'
        if o in vir_only:
            line = f'#ifdef WALK_PREFIX\n{line}#endif\n'
        more += line
    target = target.replace('    /* walker functions not yet templates */', more + '    /* walker functions not yet templates */')
    write(f'{WALK}/target.h', target)
    # the templates converted before use the same entry names
    for path in glob.glob(f'{WALK}/*.h'):
        if os.path.basename(path) in ('target.h', 'templates.h', 'prefix.h', 'unprefix.h', 'walk.h', 'proto.h'):
            continue
        operations_known = set(re.findall(r'static constexpr auto op_(\w+) =', target))
        write(path, re.sub(r'\bTarget::(' + '|'.join(sorted(operations_known, key=len, reverse=True)) + r')\b(?!_)',
                           r'Target::op_\1', read(path)))
    print(f'walker-template: {len(names)} functions, {len(operations)} lowering operations')


if __name__ == '__main__':
    main()

#!/usr/bin/env python3
"""walker-single.py: compile the walker once (doc/PLAN-walker-template.md, T5-T6).

Run after walker-template.py.  The walker's functions are templates; this
makes the one compilation of codegen/walk/ instantiate them for both targets:

  - `#ifdef WALK_PREFIX` blocks become `if constexpr (Target::is_vir)`;
  - walk/target.h spells out x64_walk_target and virbuild_walk_target;
  - the lowering prototypes move to walk/lowering.h, declared per target;
  - what codegen/vir/ calls stays virbuild_walk_f, a wrapper next to walk_f;
  - the division and switch-value templates are called directly;
  - prefix.h, unprefix.h, gen-walkprefix.py, codegen/vir/walker-instance.cpp
    and every `#define WALK_PREFIX` go.
"""
import glob
import os
import re
import sys

SRC = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
TOP = os.path.dirname(SRC)
WALK = f'{SRC}/codegen/walk'
SMALL = ['division-signed-constant', 'division-signed-power-of-two', 'division-unsigned-constant', 'switch-values']
BIG = ['statement', 'expression']
SMALL_CALLS = {'walk_switch_values_emit': 'walker_switch_values',
               'walk_division_signed_constant_check': 'walker_divide_signed_constant_check',
               'walk_division_signed_constant_emit': 'walker_divide_signed_constant',
               'walk_division_signed_power_of_two_emit': 'walker_divide_signed_power_of_two',
               'walk_division_unsigned_constant_check': 'walker_divide_unsigned_constant_check',
               'walk_division_unsigned_constant_emit': 'walker_divide_unsigned_constant'}
COMMENT = re.compile(r'/\*.*?\*/|//[^\n]*', re.S)


def read(path):
    with open(path) as f:
        return f.read()


def write(path, text):
    with open(path, 'w') as f:
        f.write(text)


def sub(text, old, new, count=1, what=''):
    if text.count(old) < 1:
        sys.exit(f'walker-single: {what}: not found: {old[:60]!r}')
    return text.replace(old, new, count)


def conditionals(text):
    """The build-specific blocks as `if constexpr`."""
    # a whole definition under #ifdef: compiled for both, used by one
    text = re.sub(r'^#ifdef WALK_PREFIX\n((?:/\*(?:(?!\*/).)*\*/\n)?template <class Target>.*?^\}\n)#endif\n', r'\1', text,
                  flags=re.M | re.S)
    # a call whose arguments differ only in one flag
    text = re.sub(r'^#ifdef WALK_PREFIX\n(\s*)(codegen_debug_local_add\([^;]*?), false,([^;]*);\n#else\n[^;]*;\n#endif\n',
                  r'\1\2, !Target::is_vir,\3;\n', text, flags=re.M)

    def block(m):
        comment, body, other = m[1] or '', m[2], m[4]
        out = f'{comment}    if constexpr (Target::is_vir) {{\n{body}    }}\n'
        if other is not None:
            out = f'{comment}    if constexpr (Target::is_vir) {{\n{body}    }} else {{\n{other}    }}\n'
        return out

    text = re.sub(r'^((?:[ \t]*/\*(?:(?!\*/).)*\*/\n)?)#ifdef WALK_PREFIX\n((?:(?!^#).*\n)*?)(#else\n((?:(?!^#).*\n)*?))?#endif\n',
                  block, text, flags=re.M)
    return text


def signatures(templates):
    """name: (result, parameters) of every declared template walk_f_t."""
    out = {}
    for m in re.finditer(r'template <class Target>\s*((?:static\s+)?)([^;(]*?)\b(walk_\w+)_t\((.*?)\);', templates, re.S):
        out[m[3]] = (' '.join(m[2].split()), ' '.join(m[4].split()))
    return out


def argument_names(params):
    if params in ('', 'void'):
        return ''
    return ', '.join(re.search(r'(\w+)\s*(?:\[[^\]]*\])*$', p.strip())[1] for p in params.split(','))


def describe():
    """The comments and notes that described the second compilation."""
    def edit(path, pattern, new):
        text = read(path)
        text, n = re.subn(pattern, new, text, count=1, flags=re.S)
        if not n:
            print(f'walker-single: {path}: nothing matched {pattern[:50]!r}', file=sys.stderr)
        write(path, text)

    edit(f'{TOP}/AGENTS.md', r'`walk/prefix\.h` is generated from.*?PLAN-vir\.md\)\.',
         'Every walker function is a template over its target (`walk/target.h`:\n'
         '    x86-64\'s lowering and the VIR builder), compiled once;\n'
         '    PLAN-walker-template.md.')
    edit(f'{TOP}/AGENTS.md', r'src/tools/gen-walkprefix\.py \[--check\][^\n]*\n', '')
    edit(f'{WALK}/statement.cpp', r'Compiled twice, like.*?see expr\.c for the rules that follow\.',
         'Every function is a template over its target (expression.cpp has the rules that follow).')
    edit(f'{WALK}/expression.cpp', r'It is compiled twice:.*?So nothing in this file may call a CPU\n \* directly:',
         'Every function is a template, walk_f_t<Target>, instantiated for x86-64\'s direct lowering (walk_f) and\n'
         ' * for the VIR builder (virbuild_walk_f).  So nothing in this file may call a CPU\n * directly:')
    edit(f'{WALK}/walk.h', r'goes through WALK_LOWER\(name\).*?WALK_LOWER_PREFIX defined\.',
         'goes through Target::op_name (target.h), x64_name (arch/x64/codegen/) for one\n'
         ' * target and virbuild_name, the VIR builder (codegen/vir/), for the other.')
    edit(f'{SRC}/codegen/vir/preir.h', r'is compiled a second time against it \(codegen/vir/walker-instance\.cpp\);',
         'is instantiated against it (virbuild_walk_target);')
    edit(f'{WALK}/statement.cpp', r'\(VIR\'s instance, under WALK_PREFIX,', '(VIR\'s instance')
    edit(f'{SRC}/.clang-format-ignore', r'(codegen/walk/(un)?prefix\.h\n)+', '')


def main():
    templates = read(f'{WALK}/templates.h')
    sigs = signatures(templates)
    vir_files = sorted(glob.glob(f'{SRC}/codegen/vir/*.cpp') + glob.glob(f'{SRC}/codegen/vir/*.h'))
    vir_files = [f for f in vir_files if not f.endswith('walker-instance.cpp')]
    used_by_vir = set()
    for f in vir_files:
        used_by_vir |= set(re.findall(r'\b(?:virbuild_)?(walk_\w+)\s*\(', COMMENT.sub(' ', read(f)))) & set(sigs)

    for f in glob.glob(f'{SRC}/**/*.[ch]*', recursive=True):
        if '/test/' not in f and not f.startswith(WALK):
            used_by_vir |= set(re.findall(r'\bvirbuild_(walk_\w+)\b', COMMENT.sub(' ', read(f)))) & set(sigs)

    # prototypes of the removed small entry points elsewhere
    header = f'{SRC}/codegen/codegen-internal.h'
    text = read(header)
    for old in SMALL_CALLS:
        text = re.sub(rf'^VPRIV[^;{{}}]*?\b{old}\([^;]*;[^\n]*\n', '', text, flags=re.M)
    write(header, text)

    # target.h: both targets written out
    target = read(f'{WALK}/target.h')
    entries = []
    for name in re.findall(r'static constexpr auto op_(\w+) =\s*&WALK_LOWER\(\w+\);', target):
        if name not in entries:
            entries.append(name)
    vir_only = {'undecl'}

    def struct(prefix, is_vir):
        lines = [f'struct {prefix}walk_target {{', f'    static constexpr bool is_vir = {is_vir};']
        for e in entries:
            if is_vir == 'true' or e not in vir_only:
                lines.append(f'    static constexpr auto op_{e} = &{prefix}{e};')
        return '\n'.join(lines + ['};'])

    write(f'{WALK}/target.h', '''/*
 * The walker's two targets (doc/PLAN-walker-template.md): what a walker
 * template calls through its `Target` parameter, x86-64's lowering and the
 * VIR builder.  Included by walk.h.
 */
#ifndef VCC_CODEGEN_WALK_TARGET_H
#define VCC_CODEGEN_WALK_TARGET_H
''' + struct('x64_', 'false') + '\n\n' + struct('virbuild_', 'true') + '\n#endif\n')

    # proto.h: the lowering prototypes out, into lowering.h
    proto = read(f'{WALK}/proto.h')
    body = proto[proto.index('VPRIV'):] if 'VPRIV' in proto else proto
    head = proto[:proto.index(body)]
    chunks, current, i = [], [], 0
    lines = body.split('\n')
    comment = False
    for line in lines:
        current.append(line)
        s = line.strip()
        if comment:
            comment = '*/' not in s
            continue
        if s.startswith('/*') and '*/' not in s:
            comment = True
            continue
        if s.startswith('#') or COMMENT.sub('', s).rstrip().endswith(';') or not s:
            chunks.append('\n'.join(current))
            current = []
    chunks.append('\n'.join(current))
    lowering, walker, in_vir = [], [], False
    for chunk in chunks:
        code = COMMENT.sub(' ', chunk).strip()
        if code.startswith('#ifdef WALK_PREFIX'):
            in_vir = True
            lowering.append('#ifdef WALK_LOWER_PREFIX')
        elif in_vir and code.startswith('#endif'):
            in_vir = False
            lowering.append(chunk)
        elif 'WALK_LOWER(' in code and not code.startswith('#'):
            lowering.append(chunk)
        elif not code.startswith(('#ifdef WALK_LOWER_PREFIX', '#undef WALK_LOWER')):
            walker.append(chunk)
    walker_text = '\n'.join(walker)
    walker_text = re.sub(r'#ifdef WALK_LOWER_PREFIX.*?#endif\n', '', walker_text, flags=re.S)
    for old in SMALL_CALLS:
        walker_text = re.sub(rf'^(?:__attribute__\(\(unused\)\) )?VPRIV[^;{{}}]*?\b{old}\([^;]*;[^\n]*\n', '', walker_text, flags=re.M)
    write(f'{WALK}/lowering.h', '''/*
 * The lowering interface: what each target defines for the walker.  No include
 * guard: walk.h includes it once per target, with WALK_LOWER_PREFIX naming the
 * second one.
 */
#undef WALK_LOWER
#ifdef WALK_LOWER_PREFIX
#define WALK_LOWER_PASTE_(p, n) p##n
#define WALK_LOWER_PASTE(p, n) WALK_LOWER_PASTE_(p, n) /* (the extra level expands the prefix first) */
#define WALK_LOWER(name) WALK_LOWER_PASTE(WALK_LOWER_PREFIX, name)
#else
#define WALK_LOWER(name) x64_##name
#endif

''' + '\n'.join(lowering).strip() + '\n')
    virbuild = ''.join(f'VPRIV {sigs[n][0]} virbuild_{n}({sigs[n][1]});\n' for n in sorted(used_by_vir))
    head = re.sub(r'/\*.*?\*/', '/*\n * The walker\'s prototypes: walk_f for x86-64\'s lowering, virbuild_walk_f for\n'
                  ' * the VIR builder, each a wrapper of the walker\'s template walk_f_t.\n */\n', head, count=1, flags=re.S)
    head = re.sub(r'#include "prefix.h"\n', '', head)
    head = re.sub(r'(/\* The lowering target.*?)?#undef WALK_LOWER\n#ifdef WALK_LOWER_PREFIX.*?#endif\n', '', head, flags=re.S)
    write(f'{WALK}/proto.h', '#ifndef VCC_CODEGEN_WALK_PROTO_H\n#define VCC_CODEGEN_WALK_PROTO_H\n' + head + walker_text.rstrip() +
          '\n\n/* what codegen/vir/ calls */\n' + virbuild + '#endif\n')

    # walk.h
    walk = read(f'{WALK}/walk.h')
    walk = re.sub(r'#include "prefix.h"[^\n]*\n', '', walk)
    walk = re.sub(r'#include "proto.h"\n#include "target.h"\n',
                  '#include "proto.h"\n#include "lowering.h"\n#ifndef VCC_CODEGEN_WALK_LOWERING_DECLARED\n'
                  '#define VCC_CODEGEN_WALK_LOWERING_DECLARED\n#define WALK_LOWER_PREFIX virbuild_\n#include "lowering.h"\n'
                  '#undef WALK_LOWER_PREFIX\n#undef WALK_LOWER\n#define WALK_LOWER(name) x64_##name\n#endif\n'
                  '#include "target.h"\n', walk)
    write(f'{WALK}/walk.h', walk)

    # the templates: one set of declarations, the small files' headers with them
    templates = re.sub(r' \* recursion among them\.  No include guard: each instantiation declares its own\. \*/\n',
                       ' * recursion among them. */\n#ifndef VCC_CODEGEN_WALK_TEMPLATES_H\n#define VCC_CODEGEN_WALK_TEMPLATES_H\n',
                       templates)
    templates = re.sub(r'(recursion among\s+\*?\s*them\.)[^*]*\*/', r'\1 */', templates)
    if 'VCC_CODEGEN_WALK_TEMPLATES_H' not in templates:
        templates = templates.replace('*/\n', '*/\n#ifndef VCC_CODEGEN_WALK_TEMPLATES_H\n#define VCC_CODEGEN_WALK_TEMPLATES_H\n', 1)
    templates += ''.join(f'#include "{b}.h"\n' for b in SMALL) + '#endif\n'
    write(f'{WALK}/templates.h', templates)

    for base in SMALL:
        h = read(f'{WALK}/{base}.h')
        h = re.sub(r'\bTarget::(?!op_)(\w+)\(', r'walk_\1_t<Target>(', h)
        write(f'{WALK}/{base}.h', h)
        os.remove(f'{WALK}/{base}.cpp')

    # a template the small headers call is used from whichever file includes
    # them first: external linkage, instantiated where it is defined
    from_headers = set()
    for base in SMALL:
        from_headers |= set(re.findall(r'\b(walk_\w+)_t<Target>', read(f'{WALK}/{base}.h'))) & set(sigs)
    t = read(f'{WALK}/templates.h')
    for n in from_headers:
        t = re.sub(rf'(template <class Target>\s*)static\s+([^;(]*?\b{n}_t\()', r'\1\2', t)
    write(f'{WALK}/templates.h', t)

    # the walker files: conditionals, direct calls, both targets' wrappers
    for base in BIG:
        text = conditionals(read(f'{WALK}/{base}.cpp'))
        for old, new in SMALL_CALLS.items():
            text = re.sub(rf'\b{old}\(', f'{new}<Target>(', text)
        # explicit instantiations: both targets (the file-by-file build)
        m = re.search(r'#ifndef WALK_PREFIX\n(.*?)#endif\n', text, re.S)
        if m:
            x64 = m[1].replace('WALK_LOWER(walk_target)', 'x64_walk_target')
            both = x64 + m[1].replace('WALK_LOWER(walk_target)', 'virbuild_walk_target')
            text = text[:m.start()] + both + text[m.end():]
            text = text.replace('/* for the walker files compiled on their own (the second instantiation is\n'
                                '   one TU, codegen/vir/walker-instance.cpp) */',
                                '/* for the walker files compiled on their own */')
        text = text.replace('WALK_LOWER(walk_target)', 'x64_walk_target')
        for n in sorted(from_headers):
            definition = rf'(template <class Target>\s*)static\s+([^;(]*?\b{n}_t\([^;{{]*?\)\s*\{{)'
            if re.search(definition, text):
                text = re.sub(definition, r'\1\2', text)
                for target_name in ('x64_walk_target', 'virbuild_walk_target'):
                    instance = f'template {sigs[n][0]} {n}_t<{target_name}>({sigs[n][1]});'
                    if f'{n}_t<{target_name}>(' not in text:
                        text = text.rstrip('\n') + '\n' + instance + '\n'
        mine = [n for n in sorted(used_by_vir) if re.search(rf'template <class Target>\s*[^;(]*?\b{n}_t\([^;]*?\)\s*\{{', text, re.S)]
        text = text.rstrip('\n') + '\n' + ''.join(
            f'\nVPRIV {sigs[n][0]} virbuild_{n}({sigs[n][1]})\n{{\n'
            f'    return {n}_t<virbuild_walk_target>({argument_names(sigs[n][1])});\n}}\n' for n in mine)
        left = re.findall(r'^#\s*if.*WALK_PREFIX.*$', text, re.M)
        if left:
            sys.exit(f'walker-single: {base}.cpp: blocks left: {left}')
        write(f'{WALK}/{base}.cpp', text)

    # the VIR files call the VIR wrappers and lowering by name
    for path in vir_files:
        text = read(path)
        new = re.sub(r'^#define WALK_(LOWER_)?PREFIX virbuild_\n', '', text, flags=re.M)
        new = re.sub(r'\bWALK_LOWER\((\w+)\)', r'virbuild_\1', new)
        new = re.sub(r'(?<![\w.>])(' + '|'.join(sorted(sigs, key=len, reverse=True)) + r')\b(?=\s*\()', r'virbuild_\1', new)
        if new != text:
            write(path, new)

    for gone in (f'{WALK}/prefix.h', f'{WALK}/unprefix.h', f'{SRC}/tools/gen-walkprefix.py', f'{SRC}/codegen/vir/walker-instance.cpp'):
        os.remove(gone)
    ci = f'{TOP}/src/ci-tests.cmake'
    write(ci, re.sub(r'^[^\n]*gen-walkprefix\.py[^\n]*\n', '', read(ci), flags=re.M))
    describe()
    print(f'walker-single: {len(entries)} lowering operations, {len(used_by_vir)} functions for codegen/vir')


if __name__ == '__main__':
    main()

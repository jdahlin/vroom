#!/usr/bin/env python3
"""namespace.py: a namespace per module (doc/PLAN-cxx-style.md C5 with C6).

  src/tools/refactor/namespace.py map MODULE DECLS > MAP
  src/tools/refactor/namespace.py wrap MODULE

`map` reads vcc-rewrite list-decls output (DECLS: "KIND NAME FILE" lines
over the whole tree) and writes the rename map of MODULE: every name with
the module's prefix declared in the module's files becomes NAMESPACE::REST,
REST in CamelCase for a type or typedef, as it is for a function or a
variable.  A name keeps its prefix (and is listed on stderr) when REST would
be a name the C or C++ library, a keyword or another declaration in the
module already uses: an unqualified call inside the namespace would find
the new name first.  Enumerators and macros are not renamed here (enum
class is its own step).

`wrap` puts each file of the module in `namespace NAMESPACE { ... }`: after
the includes that open the file, before a header's closing #endif.  A file
that defines main() is not wrapped (main stays global; its uses of the
module are qualified by the rename).
"""
import os, re, sys

SRC = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))

# MODULE: (namespace, prefixes, directories and headers relative to src/)
MODULES = {
    'ld': ('ld', ['ld_'], ['ld/', 'include/ld/', 'platform/win/pe-', 'platform/darwin/macho-linker', 'arch/a64/ld/', 'arch/x64/ld/']),
    'as': ('as', ['as_'], ['as/', 'include/as/', 'arch/a64/as/parse', 'arch/x64/as/', 'platform/darwin/apple-dialect']),
    'obj': ('obj', ['obj_'], ['obj/', 'include/obj/', 'arch/a64/obj/', 'arch/x64/obj/', 'platform/linux/elf',
                              'platform/win/coff', 'platform/win/unwind', 'platform/darwin/macho.cpp']),
    'vir': ('vir', ['vir_'], ['vir/', 'include/vir/']),
    # diag/ is compiled in the pp module (it uses pp-internal.h): they move together
    'pp': ('pp', ['pp_'], ['frontend/pp/', 'include/frontend/pp/', 'diag/', 'include/diag/']),
    'lex': ('lex', ['lex_'], ['frontend/lex/', 'include/frontend/lex/']),
    'diag': ('diag', ['diag_'], ['diag/', 'include/diag/']),
    'driver': ('driver', ['driver_'], ['driver/', 'include/driver/']),
    # the code generator but its walker (codegen/walk/), which is compiled
    # twice by #define and stays global
    'codegen': ('codegen', ['codegen_'], ['codegen/', 'include/codegen/', 'arch/a64/codegen/', 'arch/a64/vir/',
                                         'arch/x64/codegen/', 'arch/x64/vir/']),
    # the library's prefix is `v` + facility (vbuffer_append): the v goes
    'common': ('common', ['v'], ['common/', 'include/common/']),
    'port': ('port', ['v'], ['port/', 'include/port/']),
    'utils': ('utils', ['ar_', 'shell_', 'fixdep_'], ['utils/', 'include/utils/']),
    'vccd': ('vccd', ['vccd_'], ['server/', 'include/server/']),
    'cc': ('cc', ['cc_'], ['frontend/c/', 'include/frontend/c/']),
}

KEYWORDS = set('''alignas alignof and asm auto bool break case catch char class const consteval
constexpr constinit const_cast continue default delete do double dynamic_cast else enum explicit
export extern false float for friend goto if inline int long mutable namespace new noexcept not
nullptr operator or private protected public register reinterpret_cast requires return short
signed sizeof static static_assert static_cast struct switch template this thread_local throw
true try typedef typeid typename union unsigned using virtual void volatile wchar_t while main
'''.split())


# what follows `v` in the library's names (STYLE.md: v + facility)
FACILITIES = ('arena', 'region', 'buffer', 'vector', 'string', 'intern', 'digest', 'job', 'file', 'task', 'tables',
              'out_of', 'format', 'bytes', 'leb128', 'archive', 'response', 'bigint', 'softfloat', 'hash', 'clock',
              'counters', 'perf', 'stack', 'crc32c', 'defer', 'lock', 'attr', 'checked', 'size', 'xxh', 'blake3', 'sha256')


def camel(name):
    return ''.join(w[:1].upper() + w[1:] for w in name.split('_') if w)


# macro and cleanup() support: used where no namespace can follow, so global
GLOBAL_HEADERS = ('include/common/literal.h', 'include/common/scoped-cleanup.h', 'include/common/attributes.h',
                  'include/common/asan.h', 'include/common/common.h',
                  'include/common/bytes.h')  # builds its names with ##


# other hosts' code: not compiled here, so neither renamed nor checked
OTHER_HOSTS = ('codegen/walk/',  # twice-compiled, left out like other hosts' code
               'port/darwin/', 'port/wasm/', 'include/port/darwin/', 'include/port/wasm/')


def in_module(path, dirs):
    rel = os.path.relpath(os.path.normpath(os.path.join(SRC, path)), SRC)
    return any(rel.startswith(d) for d in dirs) and rel not in GLOBAL_HEADERS and not rel.startswith(OTHER_HOSTS)


def make_map(module, decls_path):
    ns, prefixes, dirs = MODULES[module]
    taken, mine, public, outside, enumerators = set(KEYWORDS), {}, {}, set(), set()
    taken |= {m[0] for m in MODULES.values()}  # pp_lex -> lex would hide namespace lex
    all_names = set()
    with open(decls_path) as f:
        for line in f:
            parts = line.split()
            if len(parts) < 3:
                continue
            kind, name, path = parts[:3]
            all_names.add(name)
            rel = os.path.relpath(os.path.normpath(os.path.join(SRC, path)), SRC)
            if rel.startswith('..') or path == '<system>':
                taken.add(name)  # the libraries' names
                outside.add(name)
                continue
            # another module's definition makes a name foreign; its prototype
            # or forward declaration of the module's name does not
            if not in_module(path, dirs) and 'decl' not in parts[3:]:
                outside.add(name)
            if in_module(path, dirs):
                taken.add(name)
                # an enumerator of a plain enum moves into the namespace with
                # its enum: uses outside are qualified, the name stays
                if kind == 'enumerator':
                    enumerators.add(name)
                if kind in ('function', 'variable', 'type', 'typedef') and 'macro' not in parts[3:]:
                    for p in prefixes:
                        if name.startswith(p) and len(name) > len(p):
                            # `v` is a prefix only before a facility: not value_of
                            if p == 'v' and not name[1:].startswith(FACILITIES):
                                continue
                            mine.setdefault(name, (kind, name[len(p):]))
                    # a name without the prefix in the module's public header is
                    # used by other modules: it moves into the namespace too
                    # (a type only by its definition: a forward declaration in the
                    # module's header of another module's type is not the module's)
                    if (rel.endswith('.h') and kind in ('function', 'type', 'typedef', 'variable')
                            and not (kind == 'type' and 'decl' in parts[3:])
                            and name not in mine
                            and not (name.startswith('cc_') and module != 'cc')):  # cc_ declared elsewhere stays global
                        public.setdefault(name, kind)
    out = {}
    for name, kind in list(public.items()):
        if name == ns and kind in ('type', 'typedef'):
            # struct pp in namespace pp would make pp::x look inside the struct
            out[name] = f'{ns}::Context'
            del public[name]
    # a type local to a function is not listed, but its name is taken too
    taken |= module_types(module)
    used = set(out.values())
    for name, (kind, rest) in sorted(mine.items()):
        new = rest
        if kind in ('type', 'typedef'):
            new = camel(rest)
        if f'{ns}::{new}' in used:
            # another name already became this one (struct pp and pp_context)
            print(f'namespace.py: {name} keeps its prefix: {ns}::{new} is taken', file=sys.stderr)
            new = name
        if new in taken and new != name:
            # keeps its name, inside the namespace all the same
            print(f'namespace.py: {name} keeps its prefix: {new} is taken', file=sys.stderr)
            new = name
        out[name] = f'{ns}::{new}'
        used.add(out[name])
    # vcc-rewrite qualifies a reference only to the module's own entity, so a
    # name another module also defines (ELF's STV_DEFAULT) can be in the map
    for name in sorted(enumerators):
        if name not in out:
            out[name] = f'{ns}::{name}'
    for name, kind in sorted(public.items()):
        if name not in out and name not in ('main', 'environ'):
            out[name] = f'{ns}::{name}'
    # a name the module also #defines (an alias or a per-configuration
    # stand-in, with its #undef and a variable of the same name) keeps its
    # name: the preprocessor's view of it differs between configurations
    for rel in module_files(module):
        with open(os.path.join(SRC, rel)) as f:
            text = f.read()
            for name in re.findall(r'^\s*#\s*define\s+(\w+)', text, re.M):
                if name in out:
                    out[name] = f'{ns}::{name}'
            # cleanup() takes a plain identifier only: such a function is not
            # renamed (inside the namespace the plain name is found)
    for name in cleanup_names():
        out.pop(name, None)
    # defined in an .inc fragment, which is neither wrapped nor rewritten
    with open(decls_path) as f:
        for line in f:
            parts = line.split()
            if len(parts) >= 3 and parts[2].endswith('.inc') and 'decl' not in parts[3:] and parts[0] != 'enumerator':
                out.pop(parts[1], None)
    # the prefixes a ## may build a name from: those where every name of the
    # tree that starts with it is the module's and only gains the namespace
    # (VIR_OP_ ## x is vir::VIR_OP_ ## x); vcc-rewrite qualifies only these
    unchanged = {k for k, v in out.items() if v == f'{ns}::{k}'}
    prefixes_seen = set()
    for name in unchanged:
        parts = name.split('_')
        for k in range(1, len(parts)):
            prefixes_seen.add('_'.join(parts[:k]) + '_')
    safe = []
    for p in sorted(prefixes_seen):
        if len(p) < 3:
            continue
        users = [n for n in all_names if n.startswith(p)]
        if users and all(n in unchanged for n in users):
            safe.append(p)
    for p in safe:
        print('PASTE', p, f'{ns}::')
    for name, new in sorted(out.items()):
        print(name, new)


INCLUDE = re.compile(r'^\s*#\s*(include|pragma once|ifndef|define|if|endif|else|elif)\b')


def brace_depth(line, depth, in_comment):
    """The brace depth after LINE, outside comments, strings and characters."""
    i, n = 0, len(line)
    if line.lstrip().startswith('#'):
        return depth, in_comment
    while i < n:
        c = line[i]
        if in_comment:
            if line.startswith('*/', i):
                in_comment = False
                i += 1
        elif line.startswith('//', i):
            break
        elif line.startswith('/*', i):
            in_comment = True
            i += 1
        elif c in '"\'':
            j = i + 1
            while j < n and line[j] != c:
                if line[j] == '\\':
                    j += 1  # an escaped character
                j += 1
            i = j
        elif c == '{':
            depth += 1
        elif c == '}':
            depth -= 1
        i += 1
    return depth, in_comment


def wrappable(text, ns):
    """Not wrapped yet; main() itself stays outside the namespace (wrap_file)."""
    return f'}} // namespace {ns}' not in text


TYPES = {}


def module_types(module):
    """The types the module's files define (empty while module_files runs)."""
    if module not in MODULES:
        return set()
    if module not in TYPES:
        TYPES[module] = set()
        names = set()
        for d in MODULES[module][2]:
            for dirpath, _, files in os.walk(SRC):
                for name in files:
                    rel = os.path.relpath(os.path.join(dirpath, name), SRC)
                    if name.endswith(('.cpp', '.h', '.inc')) and rel.startswith(d) and not rel.startswith(OTHER_HOSTS):
                        with open(os.path.join(SRC, rel), errors='surrogateescape') as f:
                            text = f.read()
                        names |= set(re.findall(r'\b(?:struct|union|class|enum(?:\s+class)?)\s+(\w+)\s*(?::[^{;]*)?\{', text))
                        names |= set(re.findall(r'\busing\s+(\w+)\s*=', text))
                        names |= set(re.findall(r'^\}\s*(\w+)\s*;', text, re.M))
        TYPES[module] = names
    return TYPES[module]


def wrap_file(path, ns, write=True):
    with open(path) as f:
        text = f.read()
    if not wrappable(text, ns):
        return False
    lines = text.split('\n')
    # the opening block: comments, blank lines and preprocessor lines
    i, in_comment, last_pp = 0, False, -1
    while i < len(lines):
        s = lines[i].strip()
        if in_comment:
            if '*/' in s:
                in_comment = False
        elif s.startswith('/*'):
            in_comment = '*/' not in s
        elif s == '' or s.startswith('//'):
            pass
        elif s.startswith('#'):
            while lines[i].rstrip().endswith('\\'):
                i += 1
            last_pp = i  # the directive's last line, after its continuations
        else:
            break
        i += 1
    start = last_pp + 1
    # a header's guard: the last #endif closes it
    end = len(lines)
    while end > 0 and lines[end - 1].strip() == '':
        end -= 1
    guarded = text.lstrip().startswith(('#ifndef', '/*')) and re.search(r'^#ifndef \w+_H\w*\s*\n#define', text, re.M)
    if guarded and lines[end - 1].strip().startswith('#endif'):
        end -= 1
    # main() stays global: the namespace ends before it and its comment
    main_at = None
    for k in range(start, end):
        if re.match(r'(int|extern "C" int)\s+main\s*\(', lines[k]) or (
                lines[k].strip() == 'int' and k + 1 < end and re.match(r'main\s*\(', lines[k + 1])):
            end = main_at = k
            while end > start and (lines[end - 1].lstrip().startswith(('/*', '*', '//')) or lines[end - 1].rstrip().endswith('*/')):
                end -= 1
            break
    if main_at is not None:
        code, comment = False, False
        for line in lines[start:end]:
            t = line.strip()
            if comment:
                comment = '*/' not in t
            elif t.startswith('/*'):
                comment = '*/' not in t
            elif not t.startswith(('#', '//')) and '{' in t:
                code = True
                break
        if not code:
            return False  # no definition besides main(), at most prototypes: stays global
    # the namespace's two braces must be in the same #if blocks (a body under
    # a feature flag that is off would leave one of them out)
    def conditionals(upto):
        depth = []
        for line in lines[:upto]:
            m = re.match(r'\s*#\s*(if|ifdef|ifndef|endif)\b', line)
            if m and m[1] == 'endif':
                if depth:
                    depth.pop()
            elif m:
                depth.append(line)
        return depth
    # open above the #if the includes are in, when the end is outside it
    while start > 0 and len(conditionals(start)) > len(conditionals(end)):
        start -= 1
    if conditionals(start) != conditionals(end):
        return False
    if not write:
        return True
    # a header (or a part, .cpp) included after code at top level would land inside the
    # namespace: close it around the include and open it again
    late_header = re.compile(r'^\s*#\s*include\s*(<[^>]+>|"[^"]+\.(h|cpp)")')
    depth, in_comment, out, foreign_open = 0, False, [], False
    block_open, block_depth = False, 0  # another namespace's block, kept outside ours
    own_types = module_types(ns)
    others = []  # the C front end's functions declared in another module's header
    if ns != 'cc':
        others = ['cc_']
    libc = re.compile(r'^\s*extern\s+char\s*\*\*\s*environ\b')  # libc's, never the module's
    foreign = re.compile(r'^(?!typedef|using|static|#)[A-Za-z_][\w :]*[\s*&]\**(' + '|'.join(others or ['$^']) + r')\w*\(')
    for k, line in enumerate(lines[start:end], start):
        if block_open or (depth == 0 and not in_comment and re.match(r'\s*namespace\s+\w', line)):
            if not block_open:
                out.append(f'}} // namespace {ns}')
                block_open, block_depth = True, 0
            out.append(line)
            before = block_depth
            block_depth, _ = brace_depth(line, block_depth, False)
            if block_depth == 0 and (before > 0 or '}' in line):
                out.append(f'namespace {ns} {{')
                block_open = False
            continue
        fwd = re.match(r'\s*(struct|union|class)\s+(\w+)\s*;', line)
        if depth == 0 and not in_comment and not foreign_open and fwd and own_types and fwd[2] not in own_types:
            # a forward declaration of another module's type stays global
            out += [f'}} // namespace {ns}', line, f'namespace {ns} {{']
            continue
        if foreign_open:
            out.append(line)
            if line.split('/*')[0].rstrip().endswith(';'):
                out.append(f'namespace {ns} {{')
                foreign_open = False
        elif depth == 0 and not in_comment and libc.match(line):
            out += [f'}} // namespace {ns}', line, f'namespace {ns} {{']
        elif depth == 0 and not in_comment and late_header.match(line):
            out += [f'}} // namespace {ns}', line, f'namespace {ns} {{']
        elif depth == 0 and not in_comment and path.endswith('.h') and foreign.match(line) and '{' not in line:
            # a prototype of another module's function: it stays global
            out += [f'}} // namespace {ns}', line]
            if line.split('/*')[0].rstrip().endswith(';'):
                out.append(f'namespace {ns} {{')
            else:
                foreign_open = True
        else:
            out.append(line)
        depth, in_comment = brace_depth(line, depth, in_comment)
    lines[start:end] = out
    end = start + len(out)
    lines[end:end] = ['', f'}} // namespace {ns}']
    lines[start:start] = ['', f'namespace {ns} {{']
    with open(path, 'w') as f:
        f.write('\n'.join(lines))
    return True


def assembly_includes():
    """The headers an assembly file includes: C++ must not reach them."""
    out = set()
    for dirpath, _, files in os.walk(SRC):
        for name in files:
            if name.endswith(('.S', '.s')):
                for m in re.finditer(r'^\s*#\s*include\s*"([^"]+)"', open(os.path.join(dirpath, name)).read(), re.M):
                    out.add(os.path.normpath(os.path.join(dirpath, m.group(1))))
    return out


def compiled_includes():
    """What the sources outside test/ include by name."""
    names = set()
    for dirpath, _, files in os.walk(SRC):
        if os.path.relpath(dirpath, SRC).startswith('test'):
            continue
        for name in files:
            if name.endswith(('.cpp', '.h', '.inc')):
                with open(os.path.join(dirpath, name), errors='surrogateescape') as f:
                    names |= set(re.findall(r'^\s*#\s*include\s*"([^"]+)"', f.read(), re.M))
    return names


def module_files(module):
    """The files wrap() puts in the namespace: the module's .cpp and .h, not a
    header an assembly file includes, not a file with main()."""
    ns, _, dirs = MODULES[module]
    asm = assembly_includes()
    included = compiled_includes()
    out = []
    for dirpath, _, files in os.walk(SRC):
        for name in sorted(files):
            path = os.path.join(dirpath, name)
            rel = os.path.relpath(path, SRC)
            if (name.endswith(('.cpp', '.h')) and any(rel.startswith(d) for d in dirs)
                    and not rel.startswith('test/') and rel not in GLOBAL_HEADERS and not rel.startswith(OTHER_HOSTS)
                    and os.path.normpath(path) not in asm):
                # a header no compiled source includes (only a test does) was never
                # seen by the declaration list: wrapped, its names would move unrenamed
                if rel.startswith('include/') and rel[len('include/'):] not in included:
                    continue
                if wrap_file(path, ns, write=False):
                    out.append(rel)
    return out


def cleanup_names():
    """Functions named in cleanup() anywhere: only a plain identifier works there."""
    names = set()
    for dirpath, _, files in os.walk(SRC):
        for name in files:
            if name.endswith(('.cpp', '.h', '.inc')):
                with open(os.path.join(dirpath, name), errors='surrogateescape') as f:
                    names |= set(re.findall(r'\b(?:VCLEANUP|cleanup)\([\s\\]*(?:\w+::)?(\w+)[\s\\]*\)', f.read()))
    return names


def export_cleanups(path, ns):
    """`using ns::f;` after a header's namespace for the cleanup() functions it defines."""
    with open(path, errors='surrogateescape') as f:
        text = f.read()
    mine = [n for n in sorted(cleanup_names()) if re.search(rf'^[\w \t*]*\b{n}\s*\([^;]*\)\s*\{{', text, re.M)]
    close = f'}} // namespace {ns}'
    if not mine or close not in text:
        return
    head, tail = text.rsplit(close, 1)
    usings = ''.join(f'\nusing {ns}::{n}; // cleanup() takes a plain identifier' for n in mine)
    with open(path, 'w', errors='surrogateescape') as f:
        f.write(head + close + usings + tail)


def wrap(module):
    ns = MODULES[module][0]
    n = 0
    for rel in module_files(module):
        if wrap_file(os.path.join(SRC, rel), ns):
            n += 1
            if rel.endswith('.h'):
                export_cleanups(os.path.join(SRC, rel), ns)
    print(f'namespace.py: {n} files of {module} wrapped in namespace {ns}', file=sys.stderr)


def main():
    if len(sys.argv) >= 4 and sys.argv[1] == 'map':
        make_map(sys.argv[2], sys.argv[3])
    elif len(sys.argv) == 3 and sys.argv[1] == 'files-regex':
        # exactly the files wrap() wraps, as clang names them (relative to src/ or absolute)
        files = module_files(sys.argv[2])
        print('(^|/src/)(' + '|'.join(re.escape(f) for f in files) + ')$')
    elif len(sys.argv) == 3 and sys.argv[1] == 'wrap':
        wrap(sys.argv[2])
    else:
        sys.exit(__doc__)


if __name__ == '__main__':
    main()

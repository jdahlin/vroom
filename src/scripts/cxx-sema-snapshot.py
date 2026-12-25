#!/usr/bin/env python3
"""The one place clang runs for the cxx-sema suite (developer-only, run rarely:
`vtest --snapshot cxx-sema`, LLVM=/usr/lib/llvm-23 or clang on PATH).  It records
clang's facts about clang's own C++ tests as checked-in files in
src/test/cxx/sema/, which `vtest cxx-sema` compares v++'s against with no
clang process:

  clang-oracle.tsv   per run (a RUN line's options): error lines, syntax-error
                     lines, the fatal and crash lines (the verdicts)
  clang-layouts.tsv  per run: clang's -fdump-record-layouts records (name,
                     sizeof/dsize/align, direct bases, fields and bit-fields)
  clang-symbols.tsv, clang-references.tsv   see their headers
  clang-types-SUITE.tsv  per run, at the places v++'s -fcxx-dump=declaration-claims
                     and type-claims claim something (the places only: nothing of
                     v++'s text goes to clang): clang's canonical type of the
                     declaration named there, of the expression there, its value
                     category and the constant it evaluates to.  The types are
                     libclang's (clang_getCanonicalType: typedefs, aliases and scopes
                     resolved by the compiler), the categories -ast-dump=json's,
                     which its ranges key.

Each file starts with the clang version and the flags used, so a drift of
clang shows in the diff; a second run changes nothing (sorted by the test
order, no times).  The only vxx it runs is for the places of its claims
(build/linux/src/v++); the RUN-line reader (src/scripts/cxx-pp.py), the cache of
clang's answers (src/scripts/cxx-parse.py, work/cxx-parse-ref) and clang's output parsers
are used here.  libclang is LIBCLANG=PATH (default the one beside clang)."""
import concurrent.futures
import glob
import hashlib
import importlib.util
import json
import os
import re
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
HELPER = sys.argv[1:2] == ['--libclang']
sys.argv = sys.argv[:1]
spec = importlib.util.spec_from_file_location('cxxparse', os.path.join(HERE, 'cxx-parse.py'))
cxxparse = importlib.util.module_from_spec(spec)
spec.loader.exec_module(cxxparse)
cxxpp = cxxparse.cxxpp
R = cxxpp.R

# ---- clang's test inputs and the parsers of clang's output (from the old src/scripts/cxx-sema.py)

OURS = os.path.join(R, 'src', 'test', 'cxx', 'sema')


LLVM_TEST = cxxparse.LLVM_TEST


# clang -cc1 has plain char signed unless told otherwise; the driver tells
# it so for aarch64 Linux, the target v++ analyses for; likewise clang -cc1
# has C++ exceptions off unless told, and the driver (and v++) has them on
TARGET = cxxparse.TRIPLE + ['-fno-signed-char', '-fcxx-exceptions', '-fexceptions']


ALIASES = ['-mconstructor-aliases']


SUITES = ('CXX', 'SemaCXX', 'SemaTemplate')


CLANG_ERROR = re.compile(r'^([^:\n]+):(\d+):\d+: (?:error|fatal error): .*?(?:\[([^\]]+)\])?$', re.M)


SYNTAX_CATEGORIES = ('Parse Issue', 'Lexical or Preprocessor Issue')


CLANG_DIAGNOSTIC = re.compile(r'^([^:\n]+):(\d+):\d+: (error|fatal error|warning|note): (.*)$', re.M)


# the notes of clang's instantiation stack (Sema::PrintInstantiationStack;
# DiagnosticSemaKinds.td's note_template_*_here, note_*_substitution_here,
# note_checking_constraints_*, note_member_synthesized_at, ...), each a link of a
# chain
INSTANTIATION_NOTE = re.compile(r'^(?:in instantiation of .* (?:requested|required) here'
                                r'|in instantiation of requirement(?: parameters)? here'
                                r'|in evaluation of exception specification for .* needed here'
                                r'|in (?:implicit|defaulted) .* first required here'
                                r'|while (?:substituting|checking|building|declaring|rewriting)\b)')


LAYOUT_LINE = re.compile(r'^ *(\d+)?(?::(?:(\d+)-(\d+)|-))? \| (.*)$')


LAYOUT_SIZES = re.compile(r'\[sizeof=(\d+), (?:dsize=(\d+), )?align=(\d+)')


LAYOUT_UNNAMED = re.compile(r'\((?:unnamed|anonymous)(?: struct| union| class)? at [^()]*?:(\d+):(\d+)\)')


LAYOUT_KEY = re.compile(r'^(?:struct|class|union) ')


LAYOUT_BASE = re.compile(r'^(.*?) \((?:primary |virtual |primary virtual )?base\)(?: \(empty\))?$')


LAYOUT_DUMPS_APART = '\n*** vcc: -fdump-record-layouts follows\n'


# clang's stack dump: "N.\tFILE:LINE:COL: what it was doing"
CRASH_FRAME = re.compile(r'^\d+\.\t(?:<eof> parser at end of file|([^:\n]+):(\d+):\d+: .*)$', re.M)


def tests():
    found = []
    for suite in SUITES:
        found += [f for f in glob.glob(os.path.join(LLVM_TEST, suite, '**', '*.cpp'), recursive=True)
                  if os.sep + 'cpp' + os.sep not in f and os.sep + 'lex' + os.sep not in f]
    found.sort()
    found += sorted(glob.glob(os.path.join(OURS, 'spec', '**', '*.cpp'), recursive=True) +
                    glob.glob(os.path.join(OURS, 'gram', '**', '*.cpp'), recursive=True))
    return found


def relative(test):
    rel = os.path.relpath(test, LLVM_TEST)
    if rel.startswith('..'):
        rel = os.path.relpath(test, R)
    return rel


def without_warnings(opts):
    """the test's options without its -W ones: a claim's check must not
    depend on a warning's analysis (clang 23's -Wthread-safety crashes on
    SemaCXX/warn-thread-safety-analysis.cpp)"""
    return [o for o in opts if not o.startswith('-W')]


def parse_record_layouts(text):
    """clang -fdump-record-layouts' records: {name: [(sizes, components)]},
    sizes (sizeof, dsize, align), components the direct ones in clang's
    order: ('vptr', offset), ('base', offset, name), ('field', offset,
    name), ('bits', bit offset, width, name).  An unnamed class's place is
    written without its file: (unnamed at LINE:COLUMN)"""
    records = {}
    for block in text.split('*** Dumping AST Record Layout')[1:]:
        name, sizes, components = None, None, []
        for line in block.split('\n'):
            m = LAYOUT_LINE.match(line)
            if not m:
                continue
            what = m.group(4)
            sized = LAYOUT_SIZES.match(what)
            if sized:
                sizes = (int(sized.group(1)), int(sized.group(2) or sized.group(1)), int(sized.group(3)))
                continue
            if m.group(1) is None:
                continue
            offset = int(m.group(1))
            if name is None:
                name = LAYOUT_UNNAMED.sub(r'(unnamed at \1:\2)', LAYOUT_KEY.sub('', what))
                if name.endswith(' (empty)'):
                    name = name[:-len(' (empty)')]
                continue
            if not what.startswith('  ') or what.startswith('   '):
                continue        # a component of a component
            what = what[2:]
            if ':' in line.split('|', 1)[0]:
                bit, width = offset * 8, 0
                if m.group(2) is not None:
                    bit += int(m.group(2))
                    width = int(m.group(3)) - int(m.group(2)) + 1
                components.append(('bits', bit, width, what.rsplit(' ', 1)[-1]))
                continue
            if re.match(r'^\(.* (?:vtable|vbase) pointer\)$', what):
                components.append(('vptr', offset))
                continue
            base = LAYOUT_BASE.match(what)
            if base:
                components.append(('base', offset,
                                   LAYOUT_UNNAMED.sub(r'(unnamed at \1:\2)', LAYOUT_KEY.sub('', base.group(1)))))
                continue
            if what.endswith(' (empty)'):
                what = what[:-len(' (empty)')]
            components.append(('field', offset, what.rsplit(' ', 1)[-1]))
        if name is not None and sizes is not None:
            records.setdefault(name, [])
            if (sizes, components) not in records[name]:
                records[name].append((sizes, components))
    return records


def clang_record_layouts(test, opts, clang, cache=True):
    """parse_record_layouts of clang's dump for the test (cached), or None.
    -fdump-record-layouts-complete lays each class out where its definition
    ends, before an attribute after the closing brace applies
    (struct A {} __attribute__((aligned(16))) dumps align 1, and clang's
    own static_assert on __alignof(A) then fails); the layouts that
    -fdump-record-layouts dumps, where the program needs them, replace those"""
    cwd, name = os.path.dirname(test), os.path.basename(test)
    opts = without_warnings(opts)

    def compute():
        texts = []
        for dump in ('-fdump-record-layouts-complete', '-fdump-record-layouts'):
            r = cxxparse.run([clang, '-cc1'] + TARGET + ['-x', 'c++'] + opts +
                             ['-fsyntax-only', '-w', dump, name], cwd, timeout=60)
            if r[0] == 'timeout':
                return None
            texts.append(r[1])
        return LAYOUT_DUMPS_APART.join(texts)
    if cache:
        text = cxxparse.cached('record-layouts-needed' + ''.join(TARGET), clang, test, opts, compute)
    else:
        text = compute()
    if text is None:
        return None
    complete, _, needed = text.partition(LAYOUT_DUMPS_APART)
    records = parse_record_layouts(complete)
    for name, laid_out in parse_record_layouts(needed).items():
        # (a name of several classes stays several, and not checkable)
        if len(laid_out) == 1 and len(records.get(name, [])) <= 1:
            records[name] = laid_out
        else:
            records.setdefault(name, [])
            records[name] += [r for r in laid_out if r not in records[name]]
    return records


def clang_defined(test, opts, clang):
    """the symbols clang -O0's object of the test defines (cached), or None"""
    cwd, name = os.path.dirname(test), os.path.basename(test)
    opts = without_warnings(opts)

    def compile_and_list():
        with tempfile.TemporaryDirectory() as d:
            obj = os.path.join(d, 'out.o')
            # the driver's -mconstructor-aliases for Linux: an inline
            # constructor's complete object variant is an alias of the base one
            r = cxxparse.run([clang, '-cc1'] + TARGET + ALIASES + ['-x', 'c++'] + opts +
                             ['-emit-obj', '-o', obj, name], cwd, timeout=60)
            if r[0] != 0 or not os.path.exists(obj):
                return None
            nm = os.path.join(os.path.dirname(clang), 'llvm-nm')
            listed = cxxparse.run([nm, '--defined-only', '--just-symbol-name', obj], d)
            if listed[0] != 0:
                return None
            return listed[1].split()
    return cxxparse.cached('symbols' + ''.join(TARGET + ALIASES), clang, test, opts, compile_and_list)


def clang_references(test, opts, clang):
    """{(line, column): {(file, line, column), ...}}: per place in the test
    file where clang's AST has a DeclRefExpr or a MemberExpr, the places of
    redeclaration chains of what it refers to, first declaration first
    (cached)"""
    cwd, name = os.path.dirname(test), os.path.basename(test)
    opts = without_warnings(opts)

    def compute():
        r = cxxparse.run([clang, '-cc1'] + TARGET + ['-x', 'c++'] + opts +
                         ['-fsyntax-only', '-ast-dump=json', name], cwd, timeout=120)
        if r[0] == 'timeout' or not r[1].strip():
            return None
        try:
            root = json.loads(r[1])
        except ValueError:
            return None
        # clang writes a place's file and line only where they change from
        # the place written before it: the walk is in the order written
        state = {'file': None, 'line': None}

        def place(loc):
            """the place of a location object, None in a macro or invalid"""
            if not isinstance(loc, dict) or not loc:
                return None
            if 'spellingLoc' in loc or 'expansionLoc' in loc:
                place(loc.get('spellingLoc'))
                place(loc.get('expansionLoc'))
                return None
            if 'file' in loc:
                state['file'] = loc['file']
            if 'line' in loc:
                state['line'] = loc['line']
            if 'col' not in loc or state['file'] is None:
                return None
            return (os.path.normpath(state['file']), state['line'], loc['col'])

        declared, previous, uses = {}, {}, []
        stack = [iter([root])]
        while stack:
            try:
                node = next(stack[-1])
            except StopIteration:
                stack.pop()
                continue
            if isinstance(node, list):
                stack.append(iter(node))
                continue
            if not isinstance(node, dict):
                continue
            here = end = None
            children = []
            for key, value in node.items():
                if key == 'loc':
                    here = place(value)
                elif key == 'range' and isinstance(value, dict):
                    place(value.get('begin'))
                    end = place(value.get('end'))
                elif isinstance(value, (dict, list)) and key not in ('referencedDecl', 'type'):
                    children.append(value)
            kind = node.get('kind', '')
            if kind.endswith('Decl') and 'id' in node and here:
                declared[node['id']] = here
                if 'previousDecl' in node:
                    previous[node['id']] = node['previousDecl']
            if kind == 'DeclRefExpr' and end and isinstance(node.get('referencedDecl'), dict):
                uses.append((end, node['referencedDecl'].get('id')))
            elif kind == 'MemberExpr' and end and node.get('referencedMemberDecl'):
                uses.append((end, node['referencedMemberDecl']))
            stack.append(iter(children))
        main = os.path.normpath(name)
        found = {}
        for (f, line, column), decl in uses:
            if f != main:
                continue
            chain, seen = [], set()
            while decl in declared and decl not in seen:
                seen.add(decl)
                chain.append(list(declared[decl]))
                decl = previous.get(decl)
            if chain:
                found.setdefault(f'{line}:{column}', []).append(chain[::-1])
        return found
    return cxxparse.cached('lookup-chain' + ''.join(TARGET), clang, test, opts, compute)


def clang_crash_line(stderr, name):
    """The line of the test file clang crashed at: the innermost place of
    its stack dump in the file (frame 1 is the current token, the rest the
    declarations it is in); at the end of the file (a pending instantiation),
    or with no place, the last diagnostic's line in the file, since what
    follows it may have been left unsaid; None when there is neither"""
    dump = stderr.find('Stack dump:')
    if dump < 0:
        return None
    lines = [int(m.group(2)) for m in CRASH_FRAME.finditer(stderr, dump) if m.group(1) == name]
    if lines:
        return max(lines)
    said = [int(m.group(2)) for m in CLANG_DIAGNOSTIC.finditer(stderr[:dump]) if m.group(1) == name]
    if said:
        return max(said)
    return None


if not HELPER:
    clang = cxxpp.find_clang()
    version = subprocess.run([clang, '--version'], capture_output=True, text=True).stdout.splitlines()[0]
    resource = os.path.join(subprocess.run([clang, '-print-resource-dir'], capture_output=True,
                                           text=True).stdout.strip(), 'include')
    TARGET_TEXT = ' '.join(TARGET)
    os.environ.setdefault('LIBCLANG', os.path.join(os.path.dirname(os.path.dirname(os.path.realpath(clang))),
                                                   'lib', 'libclang-23.so.1'))


def runs():
    jobs = []
    for t in tests():
        text = open(t, errors='replace').read()
        if re.search(r'altivec|power8-vector|-fzvector', text):
            continue
        sets = cxxpp.run_lines(t)
        if sets is None:
            continue
        if not sets and (OURS in t):
            sets = [['-std=c++20']]
        extra = []
        if re.search(r'^\s*#\s*include\s*<', text, re.M):
            extra = ['-isystem', resource]
        for o in sets:
            jobs.append((t, o + extra))
    return jobs


def crashed(r):
    return isinstance(r[0], int) and (r[0] < 0 or r[0] >= 128)


def verdicts(job):
    test, opts = job
    cwd, name = os.path.dirname(test), os.path.basename(test)

    def own(path):
        # (a line marker may name the test with directories of its path)
        return ('/' + relative(test)).endswith('/' + path)

    def diagnostics(o):
        return cxxparse.cached('diagnostics' + ''.join(TARGET), clang, test, o, lambda: list(cxxparse.run(
            [clang, '-cc1'] + TARGET + ['-x', 'c++'] + o + ['-fsyntax-only', '-fdiagnostics-show-category',
                                                             'name', '-ferror-limit', '0', name], cwd, timeout=60)))
    c = diagnostics(opts)
    if crashed(c) and without_warnings(opts) != opts:
        retry = diagnostics(without_warnings(opts))
        if retry[0] != 'timeout' and not crashed(retry):
            c = retry
    if c[0] == 'timeout':
        return 'skip=clang-timeout'
    crash_line = None
    if crashed(c):
        crash_line = clang_crash_line(c[2], name)
        if crash_line is None:
            return 'skip=clang-crashed'
    syntax, err = set(), set()
    for m in CLANG_ERROR.finditer(c[2]):
        if not own(m.group(1)):
            continue
        (syntax if m.group(3) in SYNTAX_CATEGORIES else err).add(int(m.group(2)))
    outermost, last_is_error = None, False
    raw = set(err)
    for m in list(CLANG_DIAGNOSTIC.finditer(c[2])) + [None]:
        if m is None or m.group(3) != 'note':
            if outermost is not None and own(outermost[0]):
                err.add(outermost[1])
            outermost = None
            if m is not None:
                last_is_error = m.group(3) in ('error', 'fatal error')
        elif last_is_error and INSTANTIATION_NOTE.search(m.group(4)):
            outermost = (m.group(1), int(m.group(2)))
    inst = err - raw
    fatal = re.search(r'^[^:\n]+:(\d+):\d+: fatal error:', c[2], re.M)

    def join(x):
        return ','.join(str(n) for n in sorted(x))
    d = f'err={join(err)}\tsyn={join(syntax)}'
    if inst:
        d += f'\tinst={join(inst)}'
    if fatal:
        d += f'\tfatal={fatal.group(1)}'
    if crash_line is not None:
        d += f'\tcrash={crash_line}'
    return d


def symbols(job):
    """the symbols clang -O0's object defines, for a run that has no error and exits 0; else None"""
    test, opts = job
    cwd, name = os.path.dirname(test), os.path.basename(test)
    c = cxxparse.cached('diagnostics' + ''.join(TARGET), clang, test, opts, lambda: None)
    if c is None or c[0] != 0 or CLANG_ERROR.search(c[2]):
        return None
    defined = clang_defined(test, opts, clang)
    if defined is None:
        return ['!none']
    return sorted(set(defined))


def references(job):
    """per place of a name in the test where clang's AST has a use: the redeclaration chains of what it refers to"""
    test, opts = job
    found = clang_references(test, opts, clang)
    if found is None:
        return ['!none']
    out = []
    for place in sorted(found, key=lambda p: tuple(map(int, p.split(':')))):
        main = os.path.normpath(os.path.basename(test))
        chains = [';'.join(f'{l}:{c}' if f == main else f'{f}:{l}:{c}' for f, l, c in chain) for chain in found[place]]
        out.append('\t'.join([place] + chains))
    return out


def component(c):
    return ':'.join(str(x) for x in c)


# the target's own records, in every dump and in no test
BUILTIN_RECORDS = ('std::__va_list', '__NSConstantString_tag')


def layouts(job):
    test, opts = job
    theirs = clang_record_layouts(test, opts, clang)
    if theirs is None:
        return ['!timeout']
    out = []
    for name in sorted(theirs):
        if name in BUILTIN_RECORDS:
            continue
        for (sizes, comps) in theirs[name]:
            out.append('\t'.join([name, ','.join(map(str, sizes))] + [component(c) for c in comps]))
    return out


# ---- the claims: clang's canonical types at the places v++ claims about

LIBCLANG = os.environ.get('LIBCLANG', '')


def vxx_path():
    return os.path.join(HERE, '..', '..', 'build', 'linux', 'src', 'v++')


def claim_places(job):
    """(decls, exprs) the main file has claims for in v++'s declaration-claims and type-claims: the places
    NL:NC of declared names, and (BL:BC-EL:EC, wants a value) of expressions; None when v++ refuses the run"""
    test, opts = job
    cwd, name = os.path.dirname(test), os.path.basename(test)
    cmd = [vxx_path(), '-x', 'c++', '-fsyntax-only', '-nostdinc', '--target=aarch64-unknown-linux-gnu',
           '-fcxx-dump=declaration-claims,type-claims', '-fcxx-dump-sections'] + opts + [name]
    try:
        r = subprocess.run(cmd, cwd=cwd, capture_output=True, timeout=300)
    except subprocess.TimeoutExpired:
        return None
    if r.returncode not in (0, 1):
        return None
    decls, exprs, section = set(), {}, None
    for line in r.stdout.decode('latin-1').split('\n'):
        if line.startswith('#cxx-dump '):
            section = line[10:]
            continue
        f = line.split('\t')
        if len(f) < 2 or os.path.normpath(os.path.join(cwd, f[0])) != os.path.normpath(test):
            continue
        if section == 'declaration-claims' and len(f) == 7:
            decls.add(f[6])
        elif section == 'type-claims' and len(f) in (5, 6):
            exprs[f[2]] = exprs.get(f[2], False) or len(f) == 6
    return sorted(decls, key=place_key), sorted(exprs.items(), key=lambda e: place_key(e[0].split('-')[0]))


def place_key(p):
    return tuple(int(x) for x in p.split(':'))


# the nodes that stand for the expression they wrap: an implicit conversion, a temporary, an implicit copy
# construction, the constant a context evaluated; the written expression is the first node of a range that is none
WRAPPERS = ('ImplicitCastExpr', 'ConstantExpr', 'ExprWithCleanups', 'MaterializeTemporaryExpr', 'CXXBindTemporaryExpr',
            'CXXConstructExpr', 'CXXDefaultArgExpr', 'SubstNonTypeTemplateParmExpr', 'ArrayInitLoopExpr')


def unparenthesized_kind(node):
    while node.get('kind') == 'ParenExpr' and node.get('inner'):
        node = node['inner'][0]
    return node.get('kind')


def categories(test, opts, wanted):
    """{range: [value category, qualType, kind]} for the ranges BL:BC-EL:EC, from clang's -ast-dump=json: the
    outermost node of the range that is no wrapper (an implicit conversion has the range of what it converts, an
    implicit `this` that of the member access, the rewritten form of an operator that of the operator)"""
    cwd, name = os.path.dirname(test), os.path.basename(test)
    r = cxxparse.run([clang, '-cc1'] + TARGET + ['-x', 'c++'] + without_warnings(opts) +
                     ['-fsyntax-only', '-ast-dump=json', name], cwd, timeout=120)
    if r[0] == 'timeout' or not r[1].strip():
        return None
    try:
        root = json.loads(r[1])
    except ValueError:
        return None
    state = {'file': None, 'line': None}

    def place(loc):
        # clang writes a place's file and line only where they change from the one written before it
        if not isinstance(loc, dict) or not loc:
            return None
        if 'spellingLoc' in loc or 'expansionLoc' in loc:
            place(loc.get('spellingLoc'))
            place(loc.get('expansionLoc'))
            return None
        if 'file' in loc:
            state['file'] = loc['file']
        if 'line' in loc:
            state['line'] = loc['line']
        if 'col' not in loc or state['file'] is None:
            return None
        return (os.path.normpath(state['file']), state['line'], loc['col'], loc.get('tokLen', 0))
    found, main = {}, os.path.normpath(name)
    stack = [iter([root])]
    while stack:
        try:
            node = next(stack[-1])
        except StopIteration:
            stack.pop()
            continue
        if isinstance(node, list):
            stack.append(iter(node))
            continue
        if not isinstance(node, dict):
            continue
        begin = end = None
        children = []
        for key, value in node.items():
            if key == 'range' and isinstance(value, dict):
                begin = place(value.get('begin'))
                end = place(value.get('end'))
            elif key == 'loc':
                place(value)
            elif isinstance(value, (dict, list)) and key not in ('referencedDecl', 'type'):
                children.append(value)
        cat = node.get('valueCategory')
        if cat and node.get('kind') not in WRAPPERS and begin and end and begin[0] == main and end[0] == main:
            key = f'{begin[1]}:{begin[2]}-{end[1]}:{end[2] + end[3]}'
            if key in wanted and key not in found:
                found[key] = [cat, node.get('type', {}).get('qualType', ''), unparenthesized_kind(node)]
        stack.append(iter(children))
    return found


def libclang_main():
    """--libclang: stdin {file, args, decls, exprs} -> stdout {decls, exprs}: libclang's canonical types of the
    declarations at the places (their name) and of the expressions in the ranges, the constants they evaluate to"""
    import ctypes as C
    job = json.load(sys.stdin)
    lib = C.CDLL(LIBCLANG)

    class CXString(C.Structure):
        _fields_ = [('data', C.c_void_p), ('flags', C.c_uint)]

    class CXCursor(C.Structure):
        _fields_ = [('kind', C.c_int), ('xdata', C.c_int), ('data', C.c_void_p * 3)]

    class CXType(C.Structure):
        _fields_ = [('kind', C.c_int), ('data', C.c_void_p * 2)]

    class CXSourceRange(C.Structure):
        _fields_ = [('p', C.c_void_p * 2), ('b', C.c_uint), ('e', C.c_uint)]

    class CXSourceLocation(C.Structure):
        _fields_ = [('p', C.c_void_p * 2), ('i', C.c_uint)]
    visitor = C.CFUNCTYPE(C.c_int, CXCursor, CXCursor, C.c_void_p)

    def sig(name, res, *args):
        f = getattr(lib, name)
        f.restype, f.argtypes = res, list(args)
    sig('clang_createIndex', C.c_void_p, C.c_int, C.c_int)
    sig('clang_parseTranslationUnit', C.c_void_p, C.c_void_p, C.c_char_p, C.POINTER(C.c_char_p), C.c_int,
        C.c_void_p, C.c_uint, C.c_uint)
    sig('clang_getTranslationUnitCursor', CXCursor, C.c_void_p)
    sig('clang_visitChildren', C.c_uint, CXCursor, visitor, C.c_void_p)
    sig('clang_getCursorKind', C.c_int, CXCursor)
    sig('clang_getCursorExtent', CXSourceRange, CXCursor)
    sig('clang_getCursorLocation', CXSourceLocation, CXCursor)
    sig('clang_getRangeStart', CXSourceLocation, CXSourceRange)
    sig('clang_getRangeEnd', CXSourceLocation, CXSourceRange)
    sig('clang_Location_isFromMainFile', C.c_int, CXSourceLocation)
    sig('clang_getExpansionLocation', None, CXSourceLocation, C.POINTER(C.c_void_p), C.POINTER(C.c_uint),
        C.POINTER(C.c_uint), C.POINTER(C.c_uint))
    sig('clang_getPresumedLocation', None, CXSourceLocation, C.POINTER(CXString), C.POINTER(C.c_uint),
        C.POINTER(C.c_uint))
    sig('clang_getCursorType', CXType, CXCursor)
    sig('clang_getCanonicalType', CXType, CXType)
    sig('clang_getTypeSpelling', CXString, CXType)
    sig('clang_getCString', C.c_char_p, CXString)
    sig('clang_disposeString', None, CXString)
    sig('clang_isExpression', C.c_uint, C.c_int)
    sig('clang_isDeclaration', C.c_uint, C.c_int)
    sig('clang_Cursor_Evaluate', C.c_void_p, CXCursor)
    sig('clang_EvalResult_getKind', C.c_int, C.c_void_p)
    sig('clang_EvalResult_isUnsignedInt', C.c_uint, C.c_void_p)
    sig('clang_EvalResult_getAsUnsigned', C.c_ulonglong, C.c_void_p)
    sig('clang_EvalResult_getAsLongLong', C.c_longlong, C.c_void_p)
    sig('clang_EvalResult_getAsDouble', C.c_double, C.c_void_p)
    sig('clang_EvalResult_dispose', None, C.c_void_p)

    def text(x):
        r = lib.clang_getCString(x)
        r = r.decode('utf-8', 'replace') if r else ''
        lib.clang_disposeString(x)
        return r

    def where(location):
        # the presumed place, after #line and linemarkers, as v++ counts lines
        f, line, col = CXString(), C.c_uint(), C.c_uint()
        lib.clang_getPresumedLocation(location, C.byref(f), C.byref(line), C.byref(col))
        lib.clang_disposeString(f)
        return line.value, col.value

    def spelled(t):
        return text(lib.clang_getTypeSpelling(lib.clang_getCanonicalType(t)))
    wanted_decls = set(job['decls'])
    wanted_exprs = {r: v for r, v in job['exprs']}
    # the kinds of declarations that have a type of their own at the place of their name
    named = {6, 7, 8, 9, 10, 20, 21, 24, 25, 26, 30, 36}
    out = {'decls': {}, 'exprs': {}}

    def visit(c, parent, data):
        if not lib.clang_Location_isFromMainFile(lib.clang_getCursorLocation(c)):
            return 1
        k = lib.clang_getCursorKind(c)
        if lib.clang_isExpression(k):
            ex = lib.clang_getCursorExtent(c)
            b, e = where(lib.clang_getRangeStart(ex)), where(lib.clang_getRangeEnd(ex))
            key = f'{b[0]}:{b[1]}-{e[0]}:{e[1]}'
            if key in wanted_exprs:
                ty = lib.clang_getCursorType(c)
                value = ''
                if wanted_exprs[key]:
                    ev = lib.clang_Cursor_Evaluate(c)
                    if ev:
                        kind = lib.clang_EvalResult_getKind(ev)
                        if kind == 1:
                            if lib.clang_EvalResult_isUnsignedInt(ev):
                                value = str(lib.clang_EvalResult_getAsUnsigned(ev))
                            else:
                                value = str(lib.clang_EvalResult_getAsLongLong(ev))
                        elif kind == 2:
                            value = 'f' + lib.clang_EvalResult_getAsDouble(ev).hex()
                        else:
                            value = '?'
                        lib.clang_EvalResult_dispose(ev)
                    else:
                        value = '?'
                # every cursor of the range, outermost first: the caller picks the one -ast-dump=json calls the
                # written expression, by the type's spelling
                out['exprs'].setdefault(key, []).append([text(lib.clang_getTypeSpelling(ty)), spelled(ty), value])
        elif k in named:
            l, col = where(lib.clang_getCursorLocation(c))
            key = f'{l}:{col}'
            if key in wanted_decls:
                ty = lib.clang_getCanonicalType(lib.clang_getCursorType(c))
                out['decls'][key] = [text(lib.clang_getTypeSpelling(ty))]
        return 2
    idx = lib.clang_createIndex(0, 0)
    args = [a.encode() for a in job['args']]
    tu = lib.clang_parseTranslationUnit(idx, job['file'].encode(), (C.c_char_p * len(args))(*args), len(args),
                                        None, 0, 0x200)
    if not tu:
        print(json.dumps({'error': 'no translation unit'}))
        return
    lib.clang_visitChildren(lib.clang_getTranslationUnitCursor(tu), visitor(visit), None)
    print(json.dumps(out))


def clang_types(job):
    """the lines of one run's block of clang-types-SUITE.tsv, or None when v++ claims nothing there"""
    test, opts = job
    places = claim_places(job)
    if places is None or not (places[0] or places[1]):
        return None
    decls, exprs = places
    cwd, name = os.path.dirname(test), os.path.basename(test)
    args = ['-x', 'c++', '--target=aarch64-unknown-linux-gnu', '-fno-signed-char', '-fexceptions',
            # (past the default error limit libclang answers int for types it then never forms)
            '-Wno-everything', '-ferror-limit=0'] + without_warnings(opts)
    request = json.dumps({'file': name, 'args': args, 'decls': decls, 'exprs': exprs})

    def ask_libclang():
        try:
            r = subprocess.run([sys.executable, os.path.join(HERE, 'cxx-sema-snapshot.py'), '--libclang'], cwd=cwd,
                               input=request, capture_output=True, text=True, timeout=300)
            return json.loads(r.stdout)
        except (subprocess.TimeoutExpired, ValueError):
            return {'error': 'libclang'}
    # (kept like clang's other answers: the same libclang, file, options and places give the same types)
    got = cxxparse.cached('libclang-types-3:' + hashlib.sha256(request.encode()).hexdigest(), clang, test, opts,
                          ask_libclang)
    if 'error' in got:
        return ['!libclang']
    wanted = sorted(k for k, _ in exprs)
    cats = cxxparse.cached('claim-categories-5:' + hashlib.sha256('\n'.join(wanted).encode()).hexdigest(), clang,
                           test, opts, lambda: categories(test, opts, set(wanted)))
    if cats is None:
        return ['!json']
    lines = []
    for place in decls:
        d = got['decls'].get(place)
        lines.append('\t'.join(['D', place, d[0] if d else '-']))
    for key, _ in exprs:
        found = cats.get(key)
        chosen = None
        for candidate in got['exprs'].get(key, []):
            if found and candidate[0] == found[1]:
                chosen = candidate
                break
        if chosen is None:
            lines.append(f'E\t{key}\t-')
            continue
        category, canonical, value = found[0], chosen[1], chosen[2]
        if found[2] == 'TypeTraitExpr':
            # libclang's evaluator answers 0 for every type trait, true or false
            value = '?'
        if found[2] == 'StringLiteral' and category != 'lvalue':
            # a string literal that initialises an array is a prvalue of the array's type, not what the literal alone is
            canonical = '<string literal initializing an array>'
        lines.append('\t'.join(['E', key, category, canonical, value]).rstrip('\t'))
    return lines


def main():
    if HELPER:
        libclang_main()
        return
    jobs = runs()
    with concurrent.futures.ThreadPoolExecutor(4) as ex:
        verd = list(ex.map(verdicts, jobs))
        lay = list(ex.map(layouts, jobs))
        sym = list(ex.map(symbols, jobs))
        ref = list(ex.map(references, [jobs[i] for i in range(len(jobs))]))
        types = list(ex.map(clang_types, jobs))
    where = os.path.join(HERE, '..', '..', 'src', 'test', 'cxx', 'sema')

    def head(f, what):
        f.write(f'# {what}\n# recorded by src/scripts/cxx-sema-snapshot.py (vtest --snapshot cxx-sema)\n'
                f'# {version}\n# clang -cc1 {TARGET_TEXT} -x c++ OPTIONS (options with @RESOURCE@ for clang\'s resource include directory)\n')

    def opt(o):
        return ' '.join(o).replace(resource, '@RESOURCE@')
    with open(os.path.join(where, 'clang-oracle.tsv'), 'w') as f:
        head(f, 'the verdicts: TEST TAB OPTIONS TAB skip=WHY | err=LINES TAB syn=LINES [TAB inst=LINES: of err, only the outermost use of an instantiation the clang error is in] [TAB fatal=LINE] [TAB crash=LINE]\n'
                '# (an error in an instantiation counts at its outermost use; the suite stops where clang crashed)')
        for (t, o), d in zip(jobs, verd):
            f.write(f'{relative(t)}\t{opt(o)}\t{d}\n')
    clean = [i for i, d in enumerate(verd) if 'crash=' not in d and not d.startswith('skip=')]
    with open(os.path.join(where, 'clang-layouts.tsv'), 'w') as f:
        head(f, 'record layouts: "@ TEST TAB OPTIONS" starts a run (only runs clang did not crash in), then per record\n'
                '# NAME TAB sizeof,dsize,align TAB components (vptr:OFFSET base:OFFSET:NAME field:OFFSET:NAME bits:BIT:WIDTH:NAME)\n'
                '# a run clang timed out on has the single line !timeout')
        for i in clean:
            t, o = jobs[i]
            f.write(f'@\t{relative(t)}\t{opt(o)}\n')
            for line in lay[i]:
                f.write(line + '\n')
    with open(os.path.join(where, 'clang-symbols.tsv'), 'w') as f:
        head(f, 'the symbols clang -O0\'s object defines (llvm-nm --defined-only, -mconstructor-aliases), for a run with no\n'
                '# error: TEST TAB OPTIONS TAB SYMBOL TAB SYMBOL ...; !none: clang made no object')
        for (t, o), d in zip(jobs, sym):
            if d is not None:
                f.write('\t'.join([relative(t), opt(o)] + d) + '\n')
    suites = {}
    for i in clean:
        if types[i] is not None:
            suites.setdefault(relative(jobs[i][0]).split('/')[0], []).append(i)
    for suite, members in sorted(suites.items()):
        with open(os.path.join(where, f'clang-types-{suite}.tsv'), 'w') as f:
            head(f, 'canonical types: "@ TEST TAB OPTIONS" starts a run (only runs clang did not crash in and v++ claims\n'
                    '# something in), then per place v++ claims about: D TAB ROW:COL TAB TYPE (the declaration\n'
                    '# named at ROW:COL: libclang\'s canonical type), or E TAB BEGIN-END TAB CATEGORY\n'
                    '# TAB TYPE [TAB VALUE] (the expression BEGIN-END, ROW:COL-ROW:COL: -ast-dump=json\'s category, libclang\'s\n'
                    '# canonical type, the constant it evaluates to: a decimal, fHEX for a float, ? it does not evaluate); a place with\n'
                    '# no declaration or expression in clang\'s AST is `-`; !libclang and !json: no answer for the run')
            for i in members:
                t, o = jobs[i]
                f.write(f'@\t{relative(t)}\t{opt(o)}\n')
                for line in types[i]:
                    f.write(line + '\n')
    with open(os.path.join(where, 'clang-references.tsv'), 'w') as f:
        head(f, 'name uses: "@ TEST TAB OPTIONS" starts a run (only runs clang did not crash in), then per use in the test file\n'
                '# ROW:COLUMN TAB CHAIN ...  (a chain: the declarations of what the use refers to, first declaration first,\n'
                '# FILE:ROW:COLUMN joined by ;) from -ast-dump=json; !none: no dump')
        for i in clean:
            t, o = jobs[i]
            f.write(f'@\t{relative(t)}\t{opt(o)}\n')
            for line in ref[i]:
                f.write(line + '\n')


if __name__ == '__main__':
    main()


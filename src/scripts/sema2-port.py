#!/usr/bin/env python3
"""The inventory of the migration from the old C++ analysis (sema/) to sema2 (doc/PLAN-sema2-migration.md).

    sema2-port.py scan [-j N]       read the sources with libclang -> build/sema2-port/graph.json (cached per file)
    sema2-port.py update            scan, then refresh the manifest's generated columns; judgements are kept
    sema2-port.py check             fail when the manifest's functions are not the sources' (after a scan)
    sema2-port.py set STATUS --match GLOB [--sema2 WHERE] [--note WHY] [--force]
                                    judge every function whose ID matches (unclassified ones; --force: all)
    sema2-port.py report [--package P] [--since REV]
                                    coverage by package, or the functions left in one; what changed since REV
    sema2-port.py graph             packages' dependencies, cycles, the shared state each package touches
    sema2-port.py rules [CLASS]     sema2's CLASS (DeclarationRules): each method's group, callers and fields, the
                                    fields' writers, the cycles between groups (PLAN-sema2-declarations.md D0)
    sema2-port.py candidates        unclassified functions with a sema2 function of the same name (to review)

The manifest is src/scripts/data/sema2-port.tsv, one function definition a row:

    ID  LINES  PACKAGE  STATUS  SEMA2  NOTE

ID is FILE:QUALIFIED-NAME below src/frontend/cplusplus (headers: below src/include/frontend/cplusplus), with the
parameter types when the file defines the name more than once.  STATUS is one of STATUSES below; SEMA2 is where the
behaviour is now, NOTE the gap (partial), or the reason (replaced, obsolete, out-of-scope).  A name match is a
candidate, never a judgement.

What the analysis does not see: calls through function pointers are edges to the functions named, not to those
called; a call that depends on a template parameter has no edge; an operation written by a macro belongs to the
function the macro is expanded in; two functions coupled only by a member of SemanticAnalysis have no call edge
(`graph` lists that state apart); generated tables (.inc) are not functions.  Reads and writes are not told apart.
"""
import argparse, collections, concurrent.futures, ctypes as C, fnmatch, glob, hashlib, json, os, re, shlex
import subprocess, sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
FRONT = f'{ROOT}/src/frontend/cplusplus'
HEADERS = f'{ROOT}/src/include/frontend/cplusplus'
OUT = f'{ROOT}/build/sema2-port'
MANIFEST = f'{ROOT}/src/scripts/data/sema2-port.tsv'
COMMANDS = f'{ROOT}/build/cmake/vcc/compile_commands.json'
VERSION = '3'  # of the scan's result: a change makes the cache stale

STATUSES = ['ported', 'partial', 'missing', 'replaced', 'obsolete', 'out-of-scope', 'unclassified']
DONE = {'ported', 'replaced', 'obsolete', 'out-of-scope'}
NEEDS_NOTE = {'partial', 'replaced', 'obsolete', 'out-of-scope'}

# FILE glob -> package, the first that matches (doc/PLAN-sema2-migration.md describes each)
PACKAGES = [
    ('sema/expression/constant-*', 'constant-evaluation'),
    ('sema/expression/folding.cpp', 'constant-evaluation'),
    ('sema/expression/lambda-*', 'lambdas'),
    ('sema/expression/closure-type.cpp', 'lambdas'),
    ('sema/ext/vcc/lambda-escape.cpp', 'lambdas'),
    ('sema/expression/new-*', 'new-delete'),
    ('sema/expression/delete-*', 'new-delete'),
    ('sema/expression/destructor-call.cpp', 'new-delete'),
    ('sema/basic/allocation-functions.cpp', 'new-delete'),
    ('sema/exception/*', 'exceptions'),
    ('sema/expression/throw-expression.cpp', 'exceptions'),
    ('sema/expression/standard-conversions.cpp', 'conversions-overload'),
    ('sema/overload/*', 'conversions-overload'),
    ('sema/class/conversion-function.cpp', 'conversions-overload'),
    ('sema/expression/*', 'expressions'),
    ('sema/declaration/initializer.cpp', 'initialization'),
    ('sema/declaration/structured-binding.cpp', 'initialization'),
    ('sema/declaration/coroutine-definition.cpp', 'coroutines'),
    ('sema/statement/*', 'statements'),
    ('sema/class/defaulted-comparison.cpp', 'comparisons'),
    ('sema/class/*', 'classes'),
    ('sema/template/constraints.cpp', 'constraints'),
    ('sema/template/argument-deduction.cpp', 'template-deduction'),
    ('sema/template/partial-*', 'template-deduction'),
    ('sema/template/deduction-guide.cpp', 'template-deduction'),
    ('sema/template/*', 'templates'),
    ('sema/instantiation.cpp', 'templates'),
    ('sema/basic/name-lookup.cpp', 'declarations-lookup'),
    ('sema/declaration/*', 'declarations-lookup'),
    ('sema/basic/*', 'declarations-lookup'),
    ('sema/ext/clang/*-traits.cpp', 'type-traits'),
    ('sema/ext/*', 'extensions'),
    ('sema/intro/*', 'diagnostics'),
    ('sema/*.cpp', 'model'),
    ('include:*', 'model'),
    ('emit/*', 'lowering'),
    ('vir-build/*', 'lowering'),
    ('abi/microsoft/*', 'abi-microsoft'),
    ('abi/*', 'abi-itanium'),
]
FUNCTION_KINDS = {8, 21, 24, 25, 26, 30}
RECORD_KINDS = {2, 3, 4, 31, 32}


def short(path):
    path = os.path.realpath(path)
    if path.startswith(FRONT + '/'):
        return path[len(FRONT) + 1:]
    if path.startswith(HEADERS + '/'):
        return 'include:' + path[len(HEADERS) + 1:]
    return None


def sources():
    out = []
    for d in ('sema', 'sema2', 'emit', 'vir-build', 'abi'):
        out += glob.glob(f'{FRONT}/{d}/**/*.cpp', recursive=True)
    return sorted(out)


# ---- libclang

class CXString(C.Structure):
    _fields_ = [('data', C.c_void_p), ('flags', C.c_uint)]


class CXCursor(C.Structure):
    _fields_ = [('kind', C.c_int), ('xdata', C.c_int), ('data', C.c_void_p * 3)]


class CXSourceLocation(C.Structure):
    _fields_ = [('p', C.c_void_p * 2), ('i', C.c_uint)]


class CXSourceRange(C.Structure):
    _fields_ = [('p', C.c_void_p * 2), ('b', C.c_uint), ('e', C.c_uint)]


VISITOR = C.CFUNCTYPE(C.c_int, CXCursor, CXCursor, C.c_void_p)


def libclang():
    clang = os.path.realpath('/usr/bin/clang++-23')
    beside = f'{os.path.dirname(os.path.dirname(clang))}/lib/libclang-23.so.1'
    lib = C.CDLL(os.environ.get('LIBCLANG', beside))
    P, U, I = C.c_void_p, C.c_uint, C.c_int
    for name, result, args in [
            ('clang_createIndex', P, [I, I]),
            ('clang_parseTranslationUnit', P, [P, C.c_char_p, C.POINTER(C.c_char_p), I, P, U, U]),
            ('clang_getTranslationUnitCursor', CXCursor, [P]),
            ('clang_visitChildren', U, [CXCursor, VISITOR, P]),
            ('clang_getCursorExtent', CXSourceRange, [CXCursor]),
            ('clang_getCursorLocation', CXSourceLocation, [CXCursor]),
            ('clang_getRangeStart', CXSourceLocation, [CXSourceRange]),
            ('clang_getRangeEnd', CXSourceLocation, [CXSourceRange]),
            ('clang_getExpansionLocation', None, [CXSourceLocation, C.POINTER(P), C.POINTER(U), C.POINTER(U),
                                                  C.POINTER(U)]),
            ('clang_getFileName', CXString, [P]),
            ('clang_Location_isInSystemHeader', I, [CXSourceLocation]),
            ('clang_isCursorDefinition', U, [CXCursor]),
            ('clang_getCursorReferenced', CXCursor, [CXCursor]),
            ('clang_getSpecializedCursorTemplate', CXCursor, [CXCursor]),
            ('clang_Cursor_isNull', I, [CXCursor]),
            ('clang_getCursorSemanticParent', CXCursor, [CXCursor]),
            ('clang_getCursorSpelling', CXString, [CXCursor]),
            ('clang_getCursorDisplayName', CXString, [CXCursor]),
            ('clang_getCursorUSR', CXString, [CXCursor]),
            ('clang_getNumDiagnostics', U, [P]),
            ('clang_getDiagnostic', P, [P, U]),
            ('clang_getDiagnosticSeverity', I, [P]),
            ('clang_getDiagnosticSpelling', CXString, [P]),
            ('clang_getCString', C.c_char_p, [CXString]),
            ('clang_disposeString', None, [CXString])]:
        f = getattr(lib, name)
        f.restype, f.argtypes = result, args
    return lib


def arguments(command):
    """the compile's -I, -D, -std and language options: no warnings, no precompiled header, no output"""
    words = shlex.split(command)
    keep, k = [], 1
    while k < len(words):
        w = words[k]
        if w in ('-o', '-c', '-Xclang', '-include'):
            k += 2
            continue
        if w[:2] in ('-I', '-D') or w.startswith(('-std=', '-fno-exceptions', '-fno-rtti', '-march=')):
            keep.append(w)
        k += 1
    return keep + ['-Wno-everything', '-ferror-limit=0', '-resource-dir=/usr/lib/llvm-23/lib/clang/23']


def scan_file(job):
    """one source's function definitions, the headers' of the front end among them: USR -> its facts"""
    path, command = job
    lib = libclang()

    def text(s):
        r = lib.clang_getCString(s)
        r = r.decode() if r else ''
        lib.clang_disposeString(s)
        return r

    def place(location):
        f, line = C.c_void_p(), C.c_uint()
        lib.clang_getExpansionLocation(location, C.byref(f), C.byref(line), None, None)
        return text(lib.clang_getFileName(f)) if f else '', line.value

    args = [a.encode() for a in arguments(command)]
    tu = lib.clang_parseTranslationUnit(lib.clang_createIndex(0, 0), path.encode(),
                                        (C.c_char_p * len(args))(*args), len(args), None, 0, 0)
    if not tu:
        return {'errors': [f'{path}: no translation unit']}
    errors = []
    for k in range(lib.clang_getNumDiagnostics(tu)):
        d = lib.clang_getDiagnostic(tu, k)
        if lib.clang_getDiagnosticSeverity(d) >= 3:
            errors.append(text(lib.clang_getDiagnosticSpelling(d)))
    functions, files = {}, {}

    def qualified(c, leaf):
        parts = [text(leaf(c))]
        p = lib.clang_getCursorSemanticParent(c)
        while not lib.clang_Cursor_isNull(p) and (p.kind in RECORD_KINDS or p.kind == 22):
            name = text(lib.clang_getCursorSpelling(p))
            if name and '(' not in name:
                parts.append(name)
            p = lib.clang_getCursorSemanticParent(p)
        if parts[-1] == 'cplusplus':
            parts.pop()
        return '::'.join(reversed(parts))

    def inside(facts):
        def visit(c, _parent, _data):
            if c.kind in (101, 102, 103):
                r = lib.clang_getCursorReferenced(c)
                if not lib.clang_Cursor_isNull(r):
                    if r.kind in FUNCTION_KINDS:
                        t = lib.clang_getSpecializedCursorTemplate(r)
                        if not lib.clang_Cursor_isNull(t):
                            r = t
                        facts['calls'].add(text(lib.clang_getCursorUSR(r)))
                    elif r.kind == 6:
                        owner = text(lib.clang_getCursorSpelling(lib.clang_getCursorSemanticParent(r)))
                        facts['fields'].add(f'{owner}::{text(lib.clang_getCursorSpelling(r))}')
            return 2
        return VISITOR(visit)

    def visit(c, _parent, _data):
        location = lib.clang_getCursorLocation(c)
        if lib.clang_Location_isInSystemHeader(location):
            return 1
        name, line = place(location)
        if name not in files:
            files[name] = short(name)
        ours = files[name]
        if ours is None:
            return 1
        if c.kind in FUNCTION_KINDS and lib.clang_isCursorDefinition(c):
            extent = lib.clang_getCursorExtent(c)
            _, first = place(lib.clang_getRangeStart(extent))
            _, last = place(lib.clang_getRangeEnd(extent))
            facts = {'file': ours, 'line': line, 'lines': last - first + 1,
                     'name': qualified(c, lib.clang_getCursorSpelling),
                     'display': qualified(c, lib.clang_getCursorDisplayName), 'calls': set(), 'fields': set()}
            lib.clang_visitChildren(c, inside(facts), None)
            facts['calls'], facts['fields'] = sorted(facts['calls']), sorted(facts['fields'])
            functions[text(lib.clang_getCursorUSR(c))] = facts
            return 1
        return 2

    lib.clang_visitChildren(lib.clang_getTranslationUnitCursor(tu), VISITOR(visit), None)
    return {'functions': functions, 'errors': [f'{short(path)}: {e}' for e in errors[:5]]}


def headers_digest():
    h = hashlib.sha256(VERSION.encode())
    found = [p for d in ('include', 'frontend/cplusplus') for e in ('h', 'inc')
             for p in glob.glob(f'{ROOT}/src/{d}/**/*.{e}', recursive=True)]
    for p in sorted(found):
        h.update(open(p, 'rb').read())
    return h.hexdigest()


def scan(jobs):
    if not os.path.exists(COMMANDS):
        sys.exit(f'no {COMMANDS}: (cd src && cmake --preset vcc) first')
    commands = {os.path.realpath(e['file']): e['command'] for e in json.load(open(COMMANDS))}
    os.makedirs(f'{OUT}/cache', exist_ok=True)
    common, work, results = headers_digest(), [], []
    for path in sources():
        if path not in commands:
            print(f'sema2-port: {short(path)} is not compiled by the vcc preset, left out', file=sys.stderr)
            continue
        key = hashlib.sha256((common + short(path)).encode() + open(path, 'rb').read()).hexdigest()
        cached = f'{OUT}/cache/{key}.json'
        if os.path.exists(cached):
            results.append(json.load(open(cached)))
        else:
            work.append((path, commands[path], cached))
    with concurrent.futures.ProcessPoolExecutor(jobs) as pool:
        for (_, _, cached), r in zip(work, pool.map(scan_file, [w[:2] for w in work])):
            json.dump(r, open(cached, 'w'))
            results.append(r)
    functions, errors = {}, []
    for r in results:
        errors += r['errors']
        functions.update(r.get('functions', {}))
    if errors:
        sys.exit('sema2-port: libclang reported errors, the inventory would have holes:\n  ' + '\n  '.join(errors[:20]))
    by_name = collections.Counter((f['file'], f['name']) for f in functions.values())
    for f in functions.values():
        name = f['name'] if by_name[f['file'], f['name']] == 1 else f['display']
        f['id'] = f"{f['file']}:{name}".replace('\t', ' ')
    seen = collections.Counter()
    for usr in sorted(functions, key=lambda u: (functions[u]['file'], functions[u]['line'])):
        f = functions[usr]
        seen[f['id']] += 1
        if seen[f['id']] > 1:
            f['id'] += f"#{seen[f['id']]}"
    json.dump(functions, open(f'{OUT}/graph.json', 'w'))
    return functions


def graph():
    if not os.path.exists(f'{OUT}/graph.json'):
        sys.exit('sema2-port: no graph, run scan')
    return json.load(open(f'{OUT}/graph.json'))


# ---- the manifest

def is_old(file):
    if file.startswith('sema2/'):
        return False
    if file.startswith('include:'):
        return file == 'include:sema.h' or file.startswith('include:sema/')
    return file.endswith(('.cpp', '.h'))


def package_of(file):
    for pattern, package in PACKAGES:
        if fnmatch.fnmatch(file, pattern):
            return package
    return 'model'


def manifest_parse(text):
    rows = {}
    for line in text.splitlines():
        if line and not line.startswith('#'):
            id_, lines, package, status, where, note = (line.split('\t') + [''] * 6)[:6]
            rows[id_] = {'lines': int(lines), 'package': package, 'status': status, 'sema2': where, 'note': note}
    return rows


def manifest_read(revision=None):
    if revision:
        name = os.path.relpath(MANIFEST, ROOT)
        r = subprocess.run(['git', '-C', ROOT, 'show', f'{revision}:{name}'], capture_output=True, text=True)
        return manifest_parse(r.stdout)
    return manifest_parse(open(MANIFEST).read()) if os.path.exists(MANIFEST) else {}


def manifest_write(rows):
    with open(MANIFEST, 'w') as f:
        f.write('# ID\tLINES\tPACKAGE\tSTATUS\tSEMA2\tNOTE: src/scripts/sema2-port.py (update, set); '
                'doc/PLAN-sema2-migration.md\n')
        for id_ in sorted(rows):
            r = rows[id_]
            f.write('\t'.join([id_, str(r['lines']), r['package'], r['status'], r['sema2'], r['note']]).rstrip('\t') + '\n')


def inventory(functions):
    return {f['id']: {'lines': f['lines'], 'package': package_of(f['file']), 'status': 'unclassified', 'sema2': '',
                      'note': ''} for f in functions.values() if is_old(f['file'])}


def update(functions):
    before, rows = manifest_read(), inventory(functions)
    for id_, r in rows.items():
        if id_ in before:
            for column in ('status', 'sema2', 'note'):
                r[column] = before[id_][column]
    manifest_write(rows)
    gone = [i for i in before if i not in rows]
    judged = [i for i in gone if before[i]['status'] != 'unclassified']
    print(f'{len(rows)} functions, {len([i for i in rows if i not in before])} new, {len(gone)} gone '
          f'({len(judged)} of them judged)')
    for i in judged:
        print(f"  gone: {i} ({before[i]['status']})")


def problems(rows):
    out = []
    for id_, r in rows.items():
        if r['status'] not in STATUSES:
            out.append(f"{id_}: unknown status {r['status']}")
        if r['status'] in NEEDS_NOTE and not r['note']:
            out.append(f"{id_}: {r['status']} without a note")
        if r['status'] in ('ported', 'replaced', 'partial') and not r['sema2']:
            out.append(f"{id_}: {r['status']} without its place in sema2")
        for where in r['sema2'].split():
            if not glob.glob(f'{FRONT}/sema2/{where.split(":")[0]}'):
                out.append(f'{id_}: no sema2/{where}')
    return out


def check(functions):
    rows, now = manifest_read(), inventory(functions)
    out = [f'{i}: not in the manifest' for i in now if i not in rows]
    out += [f'{i}: no longer in the sources' for i in rows if i not in now] + problems(rows)
    for line in out[:40]:
        print(line)
    print(f'sema2-port: {len(rows)} rows, {len(out)} problems')
    return bool(out)


def judge(o):
    rows, n = manifest_read(), 0
    for id_, r in rows.items():
        if fnmatch.fnmatchcase(id_, o.match) and (o.force or r['status'] == 'unclassified'):
            r.update(status=o.status, sema2=o.sema2, note=o.note)
            n += 1
    bad = problems(rows)
    if bad:
        sys.exit('\n'.join(bad[:10]))
    manifest_write(rows)
    print(f'{n} functions: {o.status}')


# ---- reports

def totals(rows, key):
    table = collections.defaultdict(lambda: collections.Counter())
    for r in rows.values():
        for group in (r[key], 'all'):
            table[group]['n'] += 1
            table[group]['lines'] += r['lines']
            table[group][r['status']] += r['lines']
            table[group]['done'] += r['lines'] * (r['status'] in DONE)
    return table


def report(o):
    rows = manifest_read()
    if o.package:
        left = [(r['lines'], i, r) for i, r in rows.items() if r['package'] == o.package and r['status'] not in DONE]
        for lines, i, r in sorted(left, key=lambda x: (-x[0], x[1])):
            print(f"{lines:5} {r['status']:12} {i}  {r['note']}")
        print(f'{len(left)} functions left, {sum(x[0] for x in left)} lines')
        return
    table = totals(rows, 'package')
    print(f"{'package':22}{'funcs':>6}{'lines':>8}{'done':>7}" + ''.join(f'{s[:9]:>10}' for s in STATUSES))
    for name in sorted(table, key=lambda k: (k == 'all', -table[k]['lines'])):
        t = table[name]
        print(f"{name:22}{t['n']:6}{t['lines']:8}{100 * t['done'] / max(t['lines'], 1):6.1f}%"
              + ''.join(f'{t[s]:10}' for s in STATUSES))
    if o.since:
        before = manifest_read(o.since)
        moves = collections.Counter()
        for i in rows.keys() | before.keys():
            a = before[i]['status'] if i in before else 'absent'
            b = rows[i]['status'] if i in rows else 'gone'
            if a != b:
                moves[a, b] += rows[i]['lines'] if i in rows else before[i]['lines']
        print(f'since {o.since} (lines):')
        for (a, b), n in moves.most_common():
            print(f'  {a} -> {b}: {n}')


def components(nodes, edges):
    """Tarjan's strongly connected components, iteratively"""
    index, low, on, stack, out = {}, {}, set(), [], []
    for root in nodes:
        if root in index:
            continue
        work = [(root, iter(edges[root]))]
        index[root] = low[root] = len(index)
        stack.append(root)
        on.add(root)
        while work:
            v, it = work[-1]
            for w in it:
                if w not in index:
                    index[w] = low[w] = len(index)
                    stack.append(w)
                    on.add(w)
                    work.append((w, iter(edges[w])))
                    break
                if w in on:
                    low[v] = min(low[v], index[w])
            else:
                work.pop()
                if work:
                    low[work[-1][0]] = min(low[work[-1][0]], low[v])
                if low[v] == index[v]:
                    part = []
                    while not part or part[-1] != v:
                        part.append(stack.pop())
                        on.discard(part[-1])
                    out.append(part)
    return out


def graph_report(functions):
    old = {u: f for u, f in functions.items() if is_old(f['file'])}
    edges = {u: [c for c in f['calls'] if c in old and c != u] for u, f in old.items()}
    parts = sorted(components(old, edges), key=len, reverse=True)
    print(f'{len(old)} functions, {sum(map(len, edges.values()))} call edges, '
          f'{sum(len(p) > 1 for p in parts)} cycles of two or more')
    for p in parts[:4]:
        if len(p) > 1:
            by = collections.Counter(package_of(old[u]['file']) for u in p)
            print(f"  cycle of {len(p)} functions, {sum(old[u]['lines'] for u in p)} lines: "
                  + ', '.join(f'{k} {n}' for k, n in by.most_common()))
    calls = collections.defaultdict(collections.Counter)
    for u, f in old.items():
        for c in edges[u]:
            a, b = package_of(f['file']), package_of(old[c]['file'])
            if a != b:
                calls[a][b] += 1
    print('\ncalls out of each package (call edges):')
    for a in sorted(calls):
        print(f'  {a}: ' + ', '.join(f'{b} {n}' for b, n in calls[a].most_common()))
    state = collections.defaultdict(set)
    records = collections.defaultdict(collections.Counter)
    for f in old.values():
        for field in f['fields']:
            owner = field.split('::')[0]
            if owner == 'SemanticAnalysis':
                state[field].add(package_of(f['file']))
            else:
                records[package_of(f['file'])][owner] += 1
    shared = sorted(state.items(), key=lambda x: (-len(x[1]), x[0]))
    print(f'\n{len(state)} members of SemanticAnalysis used, {sum(len(v) > 1 for v in state.values())} by more than '
          'one package; the most shared:')
    for name, users in shared[:40]:
        print(f"  {name.split('::')[1]}: {len(users)}")
    print('\nrecords each package reads most:')
    for a in sorted(records):
        print(f'  {a}: ' + ', '.join(f'{r} {n}' for r, n in records[a].most_common(8)))


def candidates(functions):
    new = collections.defaultdict(list)
    for f in functions.values():
        if f['file'].startswith('sema2/'):
            new[f['name'].split('::')[-1]].append(f"{f['file']}:{f['name']}")
    rows = manifest_read()
    for id_, r in sorted(rows.items()):
        name = id_.split(':', 2 if id_.startswith('include:') else 1)[-1].split('(')[0].split('::')[-1]
        if r['status'] == 'unclassified' and name in new:
            print(f"{r['lines']:5} {id_} ~ {' '.join(sorted(set(new[name]))[:3])}")


# ---- one class's methods and state (doc/PLAN-sema2-declarations.md, D0)

WRITES_AFTER = re.compile(rb'\s*(?:=(?!=)|\+=|-=|\|=|&=|\+\+|--|(?:\.|->)(?:push|clear|emplace|truncate)\b)')
WRITES_BEFORE = re.compile(rb'(?:\+\+|--|\bRestore(?:<[^;{}()]*>)?\s+\w+\s*[({])\s*$')


def scan_class(job):
    """one source's definitions of front-end functions that are of class `name` or use it"""
    path, command, name = job
    lib = libclang()

    def text(s):
        r = lib.clang_getCString(s)
        r = r.decode() if r else ''
        lib.clang_disposeString(s)
        return r

    def place(location):
        f, line, offset = C.c_void_p(), C.c_uint(), C.c_uint()
        lib.clang_getExpansionLocation(location, C.byref(f), C.byref(line), None, C.byref(offset))
        return text(lib.clang_getFileName(f)) if f else '', line.value, offset.value

    def owner(c):
        return text(lib.clang_getCursorSpelling(lib.clang_getCursorSemanticParent(c)))

    args = [a.encode() for a in arguments(command)]
    tu = lib.clang_parseTranslationUnit(lib.clang_createIndex(0, 0), path.encode(),
                                        (C.c_char_p * len(args))(*args), len(args), None, 0, 0)
    functions, files, contents = {}, {}, {}
    for k in range(lib.clang_getNumDiagnostics(tu)):
        d = lib.clang_getDiagnostic(tu, k)
        if lib.clang_getDiagnosticSeverity(d) >= 3:
            sys.exit(f'sema2-port: {short(path)}: {text(lib.clang_getDiagnosticSpelling(d))}')

    def inside(facts):
        def visit(c, _parent, _data):
            if c.kind in (101, 102, 103):
                r = lib.clang_getCursorReferenced(c)
                if lib.clang_Cursor_isNull(r):
                    return 2
                if r.kind in FUNCTION_KINDS:
                    if owner(r) == name:
                        facts['calls'].add(text(lib.clang_getCursorUSR(r)))
                elif r.kind == 6 and owner(r) == name:
                    file, _, end = place(lib.clang_getRangeEnd(lib.clang_getCursorExtent(c)))
                    _, _, start = place(lib.clang_getRangeStart(lib.clang_getCursorExtent(c)))
                    if file not in contents:
                        contents[file] = open(file, 'rb').read()
                    source = contents[file]
                    written = WRITES_AFTER.match(source, end) or WRITES_BEFORE.search(source[max(0, start - 200):start])
                    facts['writes' if written else 'reads'].add(text(lib.clang_getCursorSpelling(r)))
            return 2
        return VISITOR(visit)

    def visit(c, _parent, _data):
        location = lib.clang_getCursorLocation(c)
        if lib.clang_Location_isInSystemHeader(location):
            return 1
        file, line, _ = place(location)
        if file not in files:
            files[file] = short(file)
        if files[file] is None:
            return 1
        if c.kind in FUNCTION_KINDS and lib.clang_isCursorDefinition(c):
            facts = {'file': files[file], 'line': line, 'member': owner(c) == name,
                     'static': bool(lib.clang_CXXMethod_isStatic(c)),
                     'name': text(lib.clang_getCursorSpelling(c)), 'calls': set(), 'reads': set(), 'writes': set()}
            lib.clang_visitChildren(c, inside(facts), None)
            if facts['member'] or facts['calls'] or facts['reads'] or facts['writes']:
                for k in ('calls', 'reads', 'writes'):
                    facts[k] = sorted(facts[k])
                functions[text(lib.clang_getCursorUSR(c))] = facts
            return 1
        return 2

    lib.clang_CXXMethod_isStatic.restype, lib.clang_CXXMethod_isStatic.argtypes = C.c_uint, [CXCursor]
    lib.clang_visitChildren(lib.clang_getTranslationUnitCursor(tu), VISITOR(visit), None)
    return functions


def cycles(edges):
    """the strongly connected components of more than one node (Tarjan)"""
    index, low, stack, out = {}, {}, [], []

    def visit(v):
        index[v] = low[v] = len(index)
        stack.append(v)
        for w in edges.get(v, ()):
            if w not in index:
                visit(w)
                low[v] = min(low[v], low[w])
            elif w in stack:
                low[v] = min(low[v], index[w])
        if low[v] == index[v]:
            found = []
            while not found or found[-1] != v:
                found.append(stack.pop())
            if len(found) > 1:
                out.append(sorted(found))

    sys.setrecursionlimit(10000)
    for v in sorted(edges):
        if v not in index:
            visit(v)
    return out


def class_report(name, jobs):
    """NAME's methods, their callers and fields, as TSV; groups' cycles and the fields' writers"""
    commands = {os.path.realpath(e['file']): e['command'] for e in json.load(open(COMMANDS))}
    work = [(p, commands[p], name) for p in sources() if p.startswith(f'{FRONT}/sema2/') and p in commands]
    functions = {}
    with concurrent.futures.ProcessPoolExecutor(jobs) as pool:
        for r in pool.map(scan_class, work):
            functions.update(r)

    def group(f):
        parts = f['file'].split('/')
        return parts[2] if len(parts) > 3 else parts[-2]

    members = {u: f for u, f in functions.items() if f['member']}
    callers = collections.defaultdict(set)
    for u, f in functions.items():
        for callee in f['calls']:
            callers[callee].add(u)
    # the fields a method reaches through its calls; context apart, which every rule holds
    reach = {u: set(f['reads'] + f['writes']) for u, f in members.items()}
    changed = True
    while changed:
        changed = False
        for u, f in members.items():
            for callee in f['calls']:
                more = reach.get(callee, set()) - reach[u]
                if more:
                    reach[u] |= more
                    changed = True

    def needs(u):
        own = reach[u] - {'context'}
        return 'state' if own else 'context' if reach[u] else 'none'

    print('# METHOD\tGROUP\tFILE\tSTATIC\tNEEDS\tREADS\tWRITES\tCALLERS (' + name + ', sema2-port.py rules)')
    for u, f in sorted(members.items(), key=lambda m: (group(m[1]), m[1]['file'], m[1]['line'])):
        who = sorted({functions[c]['name'] if functions[c]['member'] else
                      f"{functions[c]['file'].split('/')[-1]}:{functions[c]['name']}" for c in callers[u]})
        print('\t'.join([f['name'], group(f), f['file'], 'static' if f['static'] else '', needs(u),
                         ','.join(f['reads']), ','.join(f['writes']), ','.join(who)]))
    fields = collections.defaultdict(lambda: (set(), set()))
    for f in functions.values():
        for k, side in (('reads', 0), ('writes', 1)):
            for field in f[k]:
                fields[field][side].add(f"{f['name']}@{group(f)}")
    print('\n# FIELD\tWRITERS\tREADERS')
    for field in sorted(fields):
        if field != 'context':
            print('\t'.join([field, ','.join(sorted(fields[field][1])), ','.join(sorted(fields[field][0]))]))
    between = collections.defaultdict(set)
    for f in members.values():
        for callee in f['calls']:
            if callee in members and group(members[callee]) != group(f):
                between[group(f)].add(group(members[callee]))
    print('\n# cycles between groups: ' + '; '.join(' '.join(c) for c in cycles(between)))
    print('# calls between groups: ' + '; '.join(f"{g} -> {' '.join(sorted(to))}" for g, to in sorted(between.items())))
    counted = collections.Counter((group(f), needs(u)) for u, f in members.items())
    for g in sorted({g for g, _ in counted}):
        print(f"# {g}: " + ', '.join(f'{counted[g, n]} {n}' for n in ('none', 'context', 'state') if counted[g, n]))


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument('command', choices=['scan', 'update', 'check', 'set', 'report', 'graph', 'candidates', 'rules'])
    p.add_argument('status', nargs='?', help='set: ' + ', '.join(STATUSES) + '; rules: the class')
    p.add_argument('-j', type=int, default=6)
    p.add_argument('--match')
    p.add_argument('--sema2', default='')
    p.add_argument('--note', default='')
    p.add_argument('--force', action='store_true')
    p.add_argument('--package')
    p.add_argument('--since')
    o = p.parse_args()
    if o.command == 'scan':
        print(f'{len(scan(o.j))} functions')
    elif o.command == 'update':
        update(scan(o.j))
    elif o.command == 'check':
        return check(scan(o.j))
    elif o.command == 'set':
        if o.status not in STATUSES or not o.match:
            p.error('set STATUS --match GLOB')
        judge(o)
    elif o.command == 'report':
        report(o)
    elif o.command == 'rules':
        class_report(o.status or 'DeclarationRules', o.j)
    elif o.command == 'graph':
        graph_report(graph())
    else:
        candidates(graph())
    return 0


if __name__ == '__main__':
    sys.exit(main())

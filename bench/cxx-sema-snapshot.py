#!/usr/bin/env python3
"""The one place clang runs for the cxx-sema suite (developer-only, run rarely:
`vtest snapshot cxx-sema`, LLVM=/usr/lib/llvm-23 or clang on PATH).  It records
clang's facts about clang's own C++ tests as checked-in files in
src/test/cxx/sema/, which `vtest suite cxx-sema` compares vpp's against with no
clang process:

  clang-oracle.tsv   per run (a RUN line's options): error lines, syntax-error
                     lines, the fatal and crash lines (the verdicts)
  clang-layouts.tsv  per run: clang's -fdump-record-layouts records (name,
                     sizeof/dsize/align, direct bases, fields and bit-fields)

Each file starts with the clang version and the flags used, so a drift of
clang shows in the diff; a second run changes nothing (sorted by the test
order, no times).  It reads the helpers of bench/cxx-sema.py (the RUN-line
reader and clang's output parsers)."""
import concurrent.futures
import importlib.util
import os
import re
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.argv = sys.argv[:1]
spec = importlib.util.spec_from_file_location('cxxsema', os.path.join(HERE, 'cxx-sema.py'))
s = importlib.util.module_from_spec(spec)
spec.loader.exec_module(s)
cxxpp, cxxparse = s.cxxpp, s.cxxparse
clang = cxxpp.find_clang()
version = subprocess.run([clang, '--version'], capture_output=True, text=True).stdout.splitlines()[0]
resource = os.path.join(subprocess.run([clang, '-print-resource-dir'], capture_output=True,
                                       text=True).stdout.strip(), 'include')
TARGET = ' '.join(s.TARGET)


def runs():
    jobs = []
    for t in s.tests():
        text = open(t, errors='replace').read()
        if re.search(r'altivec|power8-vector|-fzvector', text):
            continue
        sets = cxxpp.run_lines(t)
        if sets is None:
            continue
        if not sets and (s.OURS in t):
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

    def diagnostics(o):
        return cxxparse.cached('diagnostics' + ''.join(s.TARGET), clang, test, o, lambda: list(cxxparse.run(
            [clang, '-cc1'] + s.TARGET + ['-x', 'c++'] + o + ['-fsyntax-only', '-fdiagnostics-show-category',
                                                             'name', '-ferror-limit', '0', name], cwd, timeout=60)))
    c = diagnostics(opts)
    if crashed(c) and s.without_warnings(opts) != opts:
        retry = diagnostics(s.without_warnings(opts))
        if retry[0] != 'timeout' and not crashed(retry):
            c = retry
    if c[0] == 'timeout':
        return 'skip=clang-timeout'
    crash_line = None
    if crashed(c):
        crash_line = s.clang_crash_line(c[2], name)
        if crash_line is None:
            return 'skip=clang-crashed'
    syntax, err = set(), set()
    for m in s.CLANG_ERROR.finditer(c[2]):
        if m.group(1) != name:
            continue
        (syntax if m.group(3) in s.SYNTAX_CATEGORIES else err).add(int(m.group(2)))
    outermost, last_is_error = None, False
    raw = set(err)
    for m in list(s.CLANG_DIAGNOSTIC.finditer(c[2])) + [None]:
        if m is None or m.group(3) != 'note':
            if outermost is not None and outermost[0] == name:
                err.add(outermost[1])
            outermost = None
            if m is not None:
                last_is_error = m.group(3) in ('error', 'fatal error')
        elif last_is_error and s.INSTANTIATION_NOTE.search(m.group(4)):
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
    c = cxxparse.cached('diagnostics' + ''.join(s.TARGET), clang, test, opts, lambda: None)
    if c is None or c[0] != 0 or s.CLANG_ERROR.search(c[2]):
        return None
    defined = s.clang_defined(test, opts, clang)
    if defined is None:
        return ['!none']
    return sorted(set(defined))


def references(job):
    """per place of a name in the test where clang's AST has a use: the redeclaration chains of what it refers to"""
    test, opts = job
    found = s.clang_references(test, opts, clang)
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
    theirs = s.clang_record_layouts(test, opts, clang)
    if theirs is None:
        return ['!timeout']
    out = []
    for name in sorted(theirs):
        if name in BUILTIN_RECORDS:
            continue
        for (sizes, comps) in theirs[name]:
            out.append('\t'.join([name, ','.join(map(str, sizes))] + [component(c) for c in comps]))
    return out


def main():
    jobs = runs()
    with concurrent.futures.ThreadPoolExecutor(6) as ex:
        verd = list(ex.map(verdicts, jobs))
        lay = list(ex.map(layouts, jobs))
        sym = list(ex.map(symbols, jobs))
        ref = list(ex.map(references, [jobs[i] for i in range(len(jobs))]))
    where = os.path.join(HERE, '..', 'src', 'test', 'cxx', 'sema')

    def head(f, what):
        f.write(f'# {what}\n# recorded by bench/cxx-sema-snapshot.py (vtest snapshot cxx-sema)\n'
                f'# {version}\n# clang -cc1 {TARGET} -x c++ OPTIONS (options with @RESOURCE@ for clang\'s resource include directory)\n')

    def opt(o):
        return ' '.join(o).replace(resource, '@RESOURCE@')
    with open(os.path.join(where, 'clang-oracle.tsv'), 'w') as f:
        head(f, 'the verdicts: TEST TAB OPTIONS TAB skip=WHY | err=LINES TAB syn=LINES [TAB inst=LINES: of err, only the outermost use of an instantiation the clang error is in] [TAB fatal=LINE] [TAB crash=LINE]\n'
                '# (an error in an instantiation counts at its outermost use; the suite stops where clang crashed)')
        for (t, o), d in zip(jobs, verd):
            f.write(f'{s.relative(t)}\t{opt(o)}\t{d}\n')
    clean = [i for i, d in enumerate(verd) if 'crash=' not in d and not d.startswith('skip=')]
    with open(os.path.join(where, 'clang-layouts.tsv'), 'w') as f:
        head(f, 'record layouts: "@ TEST TAB OPTIONS" starts a run (only runs clang did not crash in), then per record\n'
                '# NAME TAB sizeof,dsize,align TAB components (vptr:OFFSET base:OFFSET:NAME field:OFFSET:NAME bits:BIT:WIDTH:NAME)\n'
                '# a run clang timed out on has the single line !timeout')
        for i in clean:
            t, o = jobs[i]
            f.write(f'@\t{s.relative(t)}\t{opt(o)}\n')
            for line in lay[i]:
                f.write(line + '\n')
    with open(os.path.join(where, 'clang-symbols.tsv'), 'w') as f:
        head(f, 'the symbols clang -O0\'s object defines (llvm-nm --defined-only, -mconstructor-aliases), for a run with no\n'
                '# error: TEST TAB OPTIONS TAB SYMBOL TAB SYMBOL ...; !none: clang made no object')
        for (t, o), d in zip(jobs, sym):
            if d is not None:
                f.write('\t'.join([s.relative(t), opt(o)] + d) + '\n')
    with open(os.path.join(where, 'clang-references.tsv'), 'w') as f:
        head(f, 'name uses: "@ TEST TAB OPTIONS" starts a run (only runs clang did not crash in), then per use in the test file\n'
                '# ROW:COLUMN TAB CHAIN ...  (a chain: the declarations of what the use refers to, first declaration first,\n'
                '# FILE:ROW:COLUMN joined by ;) from -ast-dump=json; !none: no dump')
        for i in clean:
            t, o = jobs[i]
            f.write(f'@\t{s.relative(t)}\t{opt(o)}\n')
            for line in ref[i]:
                f.write(line + '\n')


if __name__ == '__main__':
    main()


#!/usr/bin/env python3
"""The one place clang runs for `vtest sema2` (developer-only, run rarely:
`vtest --snapshot sema2`, LLVM=/usr/lib/llvm-23 or clang on PATH).  It records
clang's verdicts on its own C++ tests and ours in
src/test/cxx/sema/clang-oracle.tsv, which the suite compares v++'s against with
no clang process: per run (a RUN line's options) the error lines, the
syntax-error lines, the fatal and crash lines.

The file starts with the clang version and the flags used, so a drift of clang
shows in the diff; a second run changes nothing (sorted by the test order, no
times).  The RUN-line reader (src/scripts/cxx-pp.py) and the cache of clang's
answers (src/scripts/cxx-parse.py, work/cxx-parse-ref) are used here."""
import concurrent.futures
import glob
import importlib.util
import os
import re
import subprocess

HERE = os.path.dirname(os.path.abspath(__file__))
spec = importlib.util.spec_from_file_location('cxxparse', os.path.join(HERE, 'cxx-parse.py'))
cxxparse = importlib.util.module_from_spec(spec)
spec.loader.exec_module(cxxparse)
cxxpp = cxxparse.cxxpp
R = cxxpp.R

# ---- clang's test inputs and the parsers of clang's output

OURS = os.path.join(R, 'src', 'test', 'cxx', 'sema')


LLVM_TEST = cxxparse.LLVM_TEST


# clang -cc1 has plain char signed unless told otherwise; the driver tells
# it so for aarch64 Linux, the target v++ analyses for; likewise clang -cc1
# has C++ exceptions off unless told, and the driver (and v++) has them on
TARGET = cxxparse.TRIPLE + ['-fno-signed-char', '-fcxx-exceptions', '-fexceptions']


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


clang = cxxpp.find_clang()
version = subprocess.run([clang, '--version'], capture_output=True, text=True).stdout.splitlines()[0]
resource = os.path.join(subprocess.run([clang, '-print-resource-dir'], capture_output=True,
                                       text=True).stdout.strip(), 'include')
TARGET_TEXT = ' '.join(TARGET)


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
    elsewhere = False
    # (a line marker may name the test's file with a directory; "./NAME" is a
    # copy the test includes of itself)
    def is_main(path):
        return path == name or (path.endswith('/' + name) and path != './' + name)
    for m in CLANG_ERROR.finditer(c[2]):
        if not is_main(m.group(1)):
            # line 0: an error in another file, as the suite counts v++'s
            if m.group(3) not in SYNTAX_CATEGORIES and m.group(1) != './' + name:
                elsewhere = True
            continue
        (syntax if m.group(3) in SYNTAX_CATEGORIES else err).add(int(m.group(2)))
    outermost, last_is_error = None, False
    raw = set(err)
    for m in list(CLANG_DIAGNOSTIC.finditer(c[2])) + [None]:
        if m is None or m.group(3) != 'note':
            if outermost is not None and is_main(outermost[0]):
                err.add(outermost[1])
            outermost = None
            if m is not None:
                last_is_error = m.group(3) in ('error', 'fatal error')
        elif last_is_error and INSTANTIATION_NOTE.search(m.group(4)):
            outermost = (m.group(1), int(m.group(2)))
    inst = err - raw
    fatal = re.search(r'^[^:\n]+:(\d+):\d+: fatal error:', c[2], re.M)
    if elsewhere and not fatal:
        err.add(0)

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


def main():
    jobs = runs()
    with concurrent.futures.ThreadPoolExecutor(4) as ex:
        found = list(ex.map(verdicts, jobs))
    with open(os.path.join(OURS, 'clang-oracle.tsv'), 'w') as f:
        f.write('# the verdicts: TEST TAB OPTIONS TAB skip=WHY | err=LINES TAB syn=LINES [TAB inst=LINES: of err, only the outermost use of an instantiation the clang error is in] [TAB fatal=LINE] [TAB crash=LINE]\n'
                '# (an error in an instantiation counts at its outermost use; the suite stops where clang crashed)\n'
                '# recorded by src/scripts/sema2-oracle.py (vtest --snapshot sema2)\n'
                f'# {version}\n# clang -cc1 {TARGET_TEXT} -x c++ OPTIONS (options with @RESOURCE@ for clang\'s resource include directory)\n')
        for (t, o), d in zip(jobs, found):
            f.write(f"{relative(t)}\t{' '.join(o).replace(resource, '@RESOURCE@')}\t{d}\n")


if __name__ == '__main__':
    main()

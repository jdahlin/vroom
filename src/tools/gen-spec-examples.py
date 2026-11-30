#!/usr/bin/env python3
"""The C++ standard's examples as conformance tests (doc/PLAN-spec-examples.md).

  src/tools/gen-spec-examples.py [--draft n4861] [-j N] [--check | --render]

Reads the Markdown that bench/cxx-spec.py generated (work/spec/cxx-spec,
bench/hostenv.py SPEC) and writes, in the tree, src/test/cxx/spec/DRAFT/
manifest.tsv (per test: the rule that made it self-contained and the
expected verdict per line) and UNEXTRACTED.md (examples no rule makes
self-contained, with clang's first complaint); and, outside it (the
standard's text may not be redistributed), one test per example with code in
work/spec/conformance-examples/DRAFT/CLAUSE/STABLE.NAME.K.cpp (K the
example's position in its subclause).  --render writes only the tests, from
the manifest, without clang (bench/fetch-testsuites.sh spec, CI).  Never edit
the output by hand.

The verdicts come from the standard's comments only.  clang only chooses the
wrapping: the first rule under which clang's errors are exactly the lines the
standard marks as errors.  Rules, in order:
  plain     as written
  earlier   after the subclause's earlier examples (their error lines blanked)
  body      inside a function (no templates, namespaces or modules)
  earlier+body
  support   (not lib/) after the language-support headers ([support]), also with earlier
  library   (lib/ only) after the standard headers and using namespace std
A hand-written completion in src/test/cxx/spec/completions/STABLE.NAME.K.cpp
(SE2b; '// prefix' and '// suffix' sections, keyed by '// code-hash: H') is
tried first when it exists and its hash matches.

--check chooses again into a temporary directory and fails when manifest.tsv
or UNEXTRACTED.md differ.  Needs clang++-23 and libc++ (the harness compiles against it too).
"""
import argparse, concurrent.futures, filecmp, hashlib, os, re, shutil, subprocess, sys, tempfile

R = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
sys.path.insert(0, os.path.join(R, 'bench'))
from hostenv import SPEC  # noqa: E402  (work/spec, or $VCC_SPEC)
CLANG = os.environ.get('CLANGXX', 'clang++-23')
STD = {'n4861': 'c++20', 'n4950': 'c++23', 'n4659': 'c++17', 'n4140': 'c++14'}

EXAMPLE = re.compile(r'\[\*Example( \d+)?\*:(.*?)— \*end example\*\]', re.S)
CODE = re.compile(r'```cpp\n(.*?)```', re.S)
PARA = re.compile(r'^\*\*(\d+)\*\*', re.M)

# What core-language examples use without including it ([support]).
SUPPORT_HEADERS = ['compare', 'coroutine', 'cstddef', 'initializer_list', 'new', 'typeinfo', 'utility']
LIBRARY_HEADERS = ['algorithm', 'any', 'array', 'atomic', 'bitset', 'chrono', 'compare', 'complex',
                   'concepts', 'cstddef', 'cstdint', 'deque', 'exception', 'execution', 'functional',
                   'initializer_list', 'iostream', 'iterator', 'limits', 'list', 'map', 'memory',
                   'mutex', 'numeric', 'optional', 'ranges', 'set', 'span', 'sstream', 'string',
                   'string_view', 'thread', 'tuple', 'type_traits', 'typeinfo', 'unordered_map',
                   'utility', 'variant', 'vector']


def verdict(line):
    """The standard's verdict on one line of an example, from its // comment."""
    i = line.find('//')
    if i < 0:
        return None
    c = line[i + 2:].strip()
    low = c.lower()
    if re.match(r'(ok|well-formed)\b', low):
        return 'accept'
    if 'no diagnostic required' in low or 'ifndr' in low:
        return 'ifndr'
    if re.search(r'\bundefined behavior\b', low):
        return 'ub'
    if re.search(r'\b(not an error|not ill-formed)\b', low):
        return 'accept'
    if re.match(r'(error|ill-formed)\b', low) or re.search(r'\b(error|ill-formed)\s*[:;,.]', low):
        return 'reject'
    return None


def examples(spec):
    """(clause, stable name, k, label, paragraph, code) for every example with code."""
    for d, _, files in sorted(os.walk(spec)):
        for f in sorted(files):
            if not f.endswith('.md') or f in ('README.md', 'grammar-index.md'):
                continue
            path = os.path.join(d, f)
            clause = os.path.relpath(path, spec).split(os.sep)[0]
            text = open(path, encoding='utf-8').read()
            k = 0
            for m in EXAMPLE.finditer(text):
                blocks = CODE.findall(m.group(2))
                if not blocks:
                    continue
                k += 1
                paras = PARA.findall(text, 0, m.start())
                para = paras[-1] if paras else '0'
                label = 'Example' + (m.group(1) or '')
                yield clause, f[:-3], k, label, para, elide('\n'.join(b.rstrip('\n') for b in blocks) + '\n')


def load_overlay():
    """src/test/cxx/spec/overlay.tsv: STABLE.K, line in the example, verdict
    (accept, reject, ifndr, ub, or - for none), the paragraph that says so."""
    o = {}
    p = f'{R}/src/test/cxx/spec/overlay.tsv'
    if os.path.exists(p):
        for l in open(p, encoding='utf-8'):
            if l.strip() and not l.startswith('#'):
                ex, line, v, _why = l.rstrip('\n').split('\t')
                o.setdefault(ex, {})[int(line)] = v
    return o


OVERLAY = load_overlay()


def elide(code):
    """`if (c)  // ...`: the body is elided; an empty statement keeps the next
    line out of it.  Line numbers do not change."""
    return re.sub(r'^(\s*(?:if|while|for)\s*\(.*\))(\s*//\s*\.\.\.)', r'\1;\2', code, flags=re.M)


def code_hash(code):
    return hashlib.sha256(code.encode()).hexdigest()[:16]


def blank_errors(code):
    return ''.join('\n' if verdict(l) == 'reject' else l + '\n' for l in code.splitlines())


def completion(stable, k, code):
    p = f'{R}/src/test/cxx/spec/completions/{stable}.{k}.cpp'
    if not os.path.exists(p):
        return None
    t = open(p, encoding='utf-8').read()
    m = re.search(r'^// code-hash: (\w+)', t, re.M)
    if not m or m.group(1) != code_hash(code):
        return 'stale'
    pre = re.search(r'^// prefix\n(.*?)(?=^// suffix|\Z)', t, re.M | re.S)
    suf = re.search(r'^// suffix\n(.*)', t, re.M | re.S)
    return (pre.group(1) if pre else '', suf.group(1) if suf else '')


def candidates(clause, stable, k, code, earlier):
    comp = completion(stable, k, code)
    if isinstance(comp, tuple):
        yield 'completion', comp[0], comp[1]
    prior = ''.join(blank_errors(c) for c in earlier)
    yield 'plain', '', ''
    if prior:
        yield 'earlier', prior, ''
    if not re.search(r'^\s*(template|namespace|export|module|import|extern\s+"|#)', code, re.M):
        yield 'body', 'void spec_example_body() {\n', '}\n'
        if prior:
            yield 'earlier+body', prior + 'void spec_example_body() {\n', '}\n'
    if clause != 'lib':
        sup = ''.join(f'#include <{h}>\n' for h in SUPPORT_HEADERS)
        yield 'support', sup, ''
        if prior:
            yield 'support+earlier', sup + prior, ''
    if clause == 'lib':
        inc = ''.join(f'#include <{h}>\n' for h in LIBRARY_HEADERS) + 'using namespace std;\n'
        yield 'library', inc, ''
        if not re.search(r'^\s*(template|namespace|#)', code, re.M):
            yield 'library+body', inc + 'void spec_example_body() {\n', '}\n'


def clang_errors(path, std):
    r = subprocess.run([CLANG, f'-std={std}', '-stdlib=libc++', '-fsyntax-only', '-ferror-limit=0', '-w', path],
                       capture_output=True, text=True, timeout=60)
    errs = []
    for m in re.finditer(r'^([^:\n]+):(\d+):\d+: (?:fatal )?error: (.*)$', r.stderr, re.M):
        if os.path.basename(m.group(1)) == os.path.basename(path):
            errs.append((int(m.group(2)), m.group(3)))
    return errs


def extract(job):
    clause, stable, k, label, para, code, earlier, std, tmp = job
    lines = code.splitlines()
    marks = {i + 1: verdict(l) for i, l in enumerate(lines) if verdict(l)}
    for line, v in OVERLAY.get(f'{stable}.{k}', {}).items():
        if v == '-':
            marks.pop(line, None)
        else:
            marks[line] = v
    reject = {i for i, v in marks.items() if v == 'reject'}
    first = None
    for rule, pre, suf in candidates(clause, stable, k, code, earlier):
        off = pre.count('\n')
        src = pre + code + suf
        p = os.path.join(tmp, f'{stable}.{k}.{rule}.cpp')
        open(p, 'w', encoding='utf-8').write(src)
        errs = clang_errors(p, std)
        got = {l - off for l, _ in errs}
        if got == reject and all(off < l <= off + len(lines) for l, _ in errs):
            return clause, stable, k, label, para, code, rule, pre, suf, marks, None
        if first is None:
            bad = [(l, m) for l, m in errs if l - off not in reject]
            first = 'clang: %d: %s' % (bad[0][0] - off, bad[0][1]) if bad else \
                'clang accepts marked line(s) %s' % ','.join(map(str, sorted(reject - got)))
    return clause, stable, k, label, para, code, None, '', '', marks, first


def all_examples(spec):
    """Each example with code and the subclause's examples before it."""
    by_sub = {}
    for clause, stable, k, label, para, code in examples(spec):
        earlier = by_sub.setdefault(stable, [])
        yield clause, stable, k, label, para, code, list(earlier)
        earlier.append(code)


def header(stable, para, label, draft, rule, std):
    return (f'// [{stable}]/{para} {label}, {draft}: generated by src/tools/gen-spec-examples.py, do not edit\n'
            f'// spec-rule: {rule}\n// spec-std: {std}\n')


def choose(spec, draft, meta, jobs):
    """Pick each example's wrapping with clang; write manifest.tsv and
    UNEXTRACTED.md into meta (results.tsv there is the harness's)."""
    std = STD.get(draft, 'c++20')
    tmp = tempfile.mkdtemp(prefix='spec-examples-')
    work = [(c, s, k, lab, p, code, earlier, std, tmp)
            for c, s, k, lab, p, code, earlier in all_examples(spec)]
    with concurrent.futures.ThreadPoolExecutor(jobs) as ex:
        results = list(ex.map(extract, work))
    shutil.rmtree(tmp)
    os.makedirs(meta, exist_ok=True)
    manifest = ['# file\tlabel\tparagraph\trule\tfirst_line\taccept\treject\tifndr\tub']
    unextracted = [f'# Examples of {draft} not extracted\n',
                   'Generated by `src/tools/gen-spec-examples.py`; do not edit.  No wrapping rule made',
                   'clang\'s errors fall exactly on the lines the standard marks as errors.  Each',
                   'is a candidate for a completion (doc/PLAN-spec-examples.md SE2b) or a clang',
                   'disagreement with the standard.\n',
                   '| example | hash | reason |', '|---|---|---|']
    for clause, stable, k, label, para, code, rule, pre, suf, marks, why in results:
        rel = f'{clause}/{stable}.{k}.cpp'
        if rule is None:
            why = why.replace('|', '\\|')
            unextracted.append(f'| [{stable}]/{para} {label} (`{stable}.{k}`) | {code_hash(code)} | {why} |')
            continue
        first = header(stable, para, label, draft, rule, std).count('\n') + pre.count('\n') + 1

        def ls(v):
            return ','.join(str(first - 1 + i) for i, x in sorted(marks.items()) if x == v) or '-'
        manifest.append('\t'.join([rel, label, para, rule, str(first), ls('accept'), ls('reject'), ls('ifndr'), ls('ub')]))
    open(os.path.join(meta, 'manifest.tsv'), 'w').write('\n'.join(manifest) + '\n')
    open(os.path.join(meta, 'UNEXTRACTED.md'), 'w').write('\n'.join(unextracted) + '\n')
    n = len(results)
    ok = sum(1 for r in results if r[6])
    print(f'{draft}: {n} examples with code, {ok} extracted, {n - ok} unextracted', file=sys.stderr)


def render(spec, draft, meta, out):
    """The test files of manifest.tsv, made from the standard's text in spec
    without clang (the rule is the manifest's): into out, outside the tree,
    since the standard's text may not be redistributed."""
    std = STD.get(draft, 'c++20')
    rows = {}
    for line in open(os.path.join(meta, 'manifest.tsv')):
        if not line.startswith('#'):
            f = line.rstrip('\n').split('\t')
            rows[f[0]] = f
    os.makedirs(out, exist_ok=True)
    made = 0
    for clause, stable, k, label, para, code, earlier in all_examples(spec):
        rel = f'{clause}/{stable}.{k}.cpp'
        row = rows.pop(rel, None)
        if not row:
            continue
        rule = row[3]
        chosen = None
        for name, pre, suf in candidates(clause, stable, k, code, earlier):
            if name == rule:
                chosen = (pre, suf)
                break
        if chosen is None:
            sys.exit(f'{rel}: rule {rule} no longer applies: rerun src/tools/gen-spec-examples.py')
        pre, suf = chosen
        head = header(stable, para, label, draft, rule, std)
        if head.count('\n') + pre.count('\n') + 1 != int(row[4]):
            sys.exit(f'{rel}: the example moved: rerun src/tools/gen-spec-examples.py')
        os.makedirs(os.path.join(out, clause), exist_ok=True)
        open(os.path.join(out, rel), 'w', encoding='utf-8').write(head + pre + code + suf)
        made += 1
    if rows:
        sys.exit(f'{len(rows)} manifest rows have no example in {spec} (e.g. {next(iter(rows))}): '
                 'rerun src/tools/gen-spec-examples.py')
    print(f'gen-spec-examples: {made} files -> {out}', file=sys.stderr)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--draft', default='n4861')
    ap.add_argument('--spec', help='the generated Markdown (default SPEC/cxx-spec for n4861, else SPEC/cxx-spec-DRAFT)')
    ap.add_argument('-j', type=int, default=8)
    ap.add_argument('--check', action='store_true', help='manifest.tsv and UNEXTRACTED.md are current (needs clang)')
    ap.add_argument('--render', action='store_true', help='only write the test files from manifest.tsv (no clang)')
    a = ap.parse_args()
    spec = a.spec or f'{SPEC}/cxx-spec' + ('' if a.draft == 'n4861' else '-' + a.draft)
    meta = f'{R}/src/test/cxx/spec/{a.draft}'
    out = f'{SPEC}/conformance-examples/{a.draft}'
    if not os.path.isdir(spec):
        sys.exit(f'no {spec}: bench/fetch-testsuites.sh spec')
    if a.check:
        t = tempfile.mkdtemp()
        choose(spec, a.draft, t, a.j)
        ok = all(filecmp.cmp(os.path.join(t, n), os.path.join(meta, n), shallow=False)
                 for n in ('manifest.tsv', 'UNEXTRACTED.md'))
        shutil.rmtree(t)
        if not ok:
            sys.exit(f'{meta} is out of date: rerun src/tools/gen-spec-examples.py --draft {a.draft}')
        return
    if not a.render:
        choose(spec, a.draft, meta, a.j)
    render(spec, a.draft, meta, out)


if __name__ == '__main__':
    main()

#!/usr/bin/env python3
"""vcc on the C++ standard's examples (doc/PLAN-spec-examples.md): the tests in
work/spec/conformance-examples/DRAFT (rendered by src/tools/gen-spec-examples.py
--render), their expectations and baseline in src/test/cxx/spec/DRAFT.

  bench/cxx-spec-conformance.py [--draft n4861] [-j 8] [-v] [--check | --bless] [PAT]

Per example and per verdict line, vcc's verdict against the standard's (the
manifest that src/tools/gen-spec-examples.py wrote).  A scored line is:
  pass     accept: no error on it; reject: a (non-refusal) error on it
  refused  vcc said "the rules of [X] are not implemented yet" on it, or, for a
           reject line, its only errors were refusals
Each error line is compiled alone (the other error lines blanked where that
leaves the rest intact, so line numbers stay); an accept line is wrong only
when vcc reports an error on it both as written and with the error lines
blanked.
  wrong    accept: an error on it; reject: accepted
An example without verdict lines has one implicit accept line (the whole
example compiles), and an error on an unmarked line makes the example fail
(counted as 'wrong' in the example score).  Lines marked 'no diagnostic
required' or 'undefined behavior' are listed, not scored.

The score is pass / scored lines (and whole examples passing / examples), by
clause and overall; unextracted examples (UNEXTRACTED.md) are counted apart.
--check: no line that passes in results.tsv fails now, and no line listed as
failing passes (rerun with --bless, in the same commit as the fix).
"""
import argparse, collections, concurrent.futures, fnmatch, os, re, shutil, subprocess, sys, tempfile

R = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(R, 'bench'))
from hostenv import SPEC  # noqa: E402  (work/spec, or $VCC_SPEC)
LIBCXX = os.environ.get('LIBCXX_INC', '/usr/lib/llvm-23/include/c++/v1')
# A refusal: vcc says it lacks the rule, not that the program breaks it.
REFUSAL = re.compile(r'are not implemented yet|does not handle .* yet')


def vpp_path(bin_dir):
    for d in [bin_dir, os.environ.get('VCC_BIN'), f'{R}/build/linux/src', f'{R}/build/src',
              '/source/vroom/build/linux/src']:
        if d and os.path.exists(os.path.join(d, 'vpp')):
            return os.path.join(d, 'vpp')
    sys.exit('no vpp: cmake --build --preset vcc, or --bin-dir')


def lines(field):
    return [] if field == '-' else [int(x) for x in field.split(',')]


def compile_variant(vpp, std, path, text, tmp):
    """vcc's errors on TEXT (one variant of the example at PATH): [(line, message)], crashed."""
    v = os.path.join(tmp, os.path.basename(path))
    open(v, 'w').write(text)
    try:
        r = subprocess.run([vpp, '-x', 'c++', f'-std={std}', '-nostdinc++', '-isystem', LIBCXX, '-fsyntax-only', v],
                           capture_output=True, text=True, timeout=30)
        out, crashed = r.stderr, r.returncode not in (0, 1)
    except subprocess.TimeoutExpired:
        out, crashed = 'timeout', True
    errs = []
    for m in re.finditer(r'^[^:\n]*' + re.escape(os.path.basename(v)) + r':(\d+):(\d+): (?:fatal )?error: (.*)$',
                         out, re.M):
        line = int(m.group(1))
        # "expected ';'" at the first column of a line is about the line before it
        if m.group(2) == '1' and 'expected' in m.group(3):
            line -= 1
        errs.append((line, m.group(3)))
    if crashed and not errs:
        errs = [(0, out.strip()[-200:] or 'crashed')]
    return errs, crashed


def run(job):
    """One example: a variant with every error line blanked (scores the accept
    lines and the example as a whole), then one variant per error line with the
    other error lines blanked (vcc may stop at a function's first error)."""
    vpp, base, entry = job
    rel, label, para, rule, first, acc, rej, ifndr, ub = entry
    path = os.path.join(base, rel)
    text = open(path).read()
    std = re.search(r'^// spec-std: (\S+)', text, re.M).group(1)
    src = text.split('\n')
    acc, rej = lines(acc), lines(rej)
    marked = set(acc) | set(rej) | set(lines(ifndr)) | set(lines(ub))

    def code(l):
        return l.split('//')[0].strip()

    def blankable():
        """The error lines that can go without breaking their neighbours: a line
        that follows a complete statement or declaration (not `for (...)`, not
        `x =`), with its brackets balanced or, when it opens a {, with the lines
        through the matching } (a multi-line declaration)."""
        spans = {}
        for l in rej:
            prev = next((code(src[i]) for i in range(l - 2, -1, -1) if code(src[i])), '')
            if prev and prev[-1] not in ';{}:' and not prev.startswith('#'):
                continue
            c = code(src[l - 1])
            depth = sum(c.count(a) - c.count(b) for a, b in ('()', '[]', '{}'))
            if depth == 0:
                spans[l] = [l]
                continue
            if depth < 0 or c.count('{') <= c.count('}'):
                continue
            span, d, i = [l], c.count('{') - c.count('}'), l
            while d > 0 and i < len(src):
                i += 1
                span.append(i)
                d += code(src[i - 1]).count('{') - code(src[i - 1]).count('}')
            if d == 0 and not (set(span[1:]) & (set(acc) | set(rej))):
                spans[l] = span
        return spans
    spans = blankable()

    def without(keep):
        gone = {i for l, s in spans.items() if l != keep for i in s}
        return '\n'.join('' if i + 1 in gone else l for i, l in enumerate(src))
    tmp = tempfile.mkdtemp(prefix='spec-ex-')
    try:
        res, why, ex = {}, [], 'pass'
        # the accept lines: an error on one counts only when it is there both in the
        # example as written and with the error lines gone (each alone can mislead:
        # vcc may stop at the first error, and a blanked line can change a class)
        full, fcrash = compile_variant(vpp, std, path, text, tmp)
        errs, crashed = compile_variant(vpp, std, path, without(None), tmp)
        freal = {l for l, m in full if not REFUSAL.search(m)}
        real = {l for l, m in errs if not REFUSAL.search(m)} & (freal | {0})
        refused = {l for l, m in errs if REFUSAL.search(m)}
        crashed = crashed or fcrash
        for l in acc:
            res[l] = 'refused' if l in refused else ('wrong' if l in real or crashed else 'pass')
        stray = (real - marked) or (crashed and {0})
        if stray:
            ex = 'wrong'
            why.append([m for l, m in errs + full if l in stray][0])
        elif refused - marked:
            ex = 'refused'
            why.append(errs[0][1])
        if not acc and not rej:
            res[0] = ex
        base_err = {l for l, m in errs}
        for l in rej:
            e, c = compile_variant(vpp, std, path, without(l), tmp)
            # an error on the line, in this variant or as written, or an error the
            # line brought (vcc may put it on the declaration that contains it)
            hit = [m for k, m in e + full if k == l and not REFUSAL.search(m)] or \
                [m for k, m in e if k not in base_err and k not in marked - {l} and not REFUSAL.search(m)]
            if hit:
                res[l] = 'pass'
            elif e and all(REFUSAL.search(m) for _, m in e):
                res[l] = 'refused'
                why.append(e[0][1])
            else:
                res[l] = 'wrong'
                why.append(f'line {l}: ' + (e[0][1] if e else 'accepted'))
        if ex == 'pass' or (ex == 'refused' and 'wrong' in res.values()):
            if 'wrong' in res.values():
                ex = 'wrong'
            elif 'refused' in res.values():
                ex = 'refused'
        if ex != 'pass' and not why:
            why.append(errs[0][1] if errs else 'accepted')
        return rel, res, ex, why[0] if why else ''
    finally:
        shutil.rmtree(tmp)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--draft', default='n4861')
    ap.add_argument('-j', type=int, default=8)
    ap.add_argument('-v', action='store_true', help='list every example that does not pass, with vcc\'s first error')
    ap.add_argument('--bin-dir')
    ap.add_argument('--check', action='store_true')
    ap.add_argument('--bless', action='store_true')
    ap.add_argument('pat', nargs='?', default='*')
    a = ap.parse_args()
    vpp = vpp_path(a.bin_dir)
    base = f'{R}/src/test/cxx/spec/{a.draft}'
    tests = f'{SPEC}/conformance-examples/{a.draft}'
    if not os.path.isdir(tests):
        sys.exit(f'no {tests}: bench/fetch-testsuites.sh spec (or src/tools/gen-spec-examples.py --render)')
    entries = [l.rstrip('\n').split('\t') for l in open(f'{base}/manifest.tsv') if not l.startswith('#')]
    entries = [e for e in entries if fnmatch.fnmatch(e[0], a.pat) or fnmatch.fnmatch(os.path.basename(e[0]), a.pat)]
    unextracted = collections.Counter()
    for l in open(f'{base}/UNEXTRACTED.md'):
        m = re.match(r'\| \[([^\]]+)\]', l)
        if m:
            unextracted['?'] += 1
    with concurrent.futures.ThreadPoolExecutor(a.j) as ex:
        results = sorted(ex.map(run, [(vpp, tests, e) for e in entries]))

    by = collections.defaultdict(collections.Counter)
    for rel, res, exv, why in results:
        c = by[rel.split('/')[0]]
        for v in res.values():
            c['l_' + v] += 1
        c['e_' + exv] += 1
    tot = collections.Counter()
    for c in by.values():
        tot.update(c)

    def row(name, c):
        nl = c['l_pass'] + c['l_refused'] + c['l_wrong']
        ne = c['e_pass'] + c['e_refused'] + c['e_wrong']
        pct = lambda x, n: '%5.1f%%' % (100.0 * x / n) if n else '    -'
        return '%-8s %5d %s %5d %5d | %4d %s %4d %4d' % (
            name, nl, pct(c['l_pass'], nl), c['l_refused'], c['l_wrong'],
            ne, pct(c['e_pass'], ne), c['e_refused'], c['e_wrong'])
    print(f'{a.draft}: vcc against the standard\'s verdicts')
    print('%-8s %5s %6s %5s %5s | %4s %6s %4s %4s' % ('clause', 'lines', 'pass', 'refus', 'wrong', 'exs', 'pass', 'ref', 'wrng'))
    for k in sorted(by):
        print(row(k, by[k]))
    print(row('total', tot))
    lang = collections.Counter()
    for k, c in by.items():
        if k != 'lib':
            lang.update(c)
    print(row('language', lang))
    print(f'not extracted: {unextracted["?"]} examples (UNEXTRACTED.md)')
    if a.v:
        for rel, res, exv, why in results:
            if exv != 'pass':
                print(f'  {exv:8} {rel}: {why}')

    rpath = f'{base}/results.tsv'
    now = {}
    for rel, res, exv, why in results:
        for l, v in res.items():
            now[f'{rel}:{l}'] = v
    if a.bless:
        old = {}
        if os.path.exists(rpath) and a.pat != '*':
            old = dict(l.rstrip('\n').split('\t') for l in open(rpath) if not l.startswith('#'))
        old.update(now)
        with open(rpath, 'w') as f:
            f.write('# FILE:LINE (0: the example as a whole)\toutcome; bench/cxx-spec-conformance.py --bless\n')
            for k in sorted(old):
                f.write(f'{k}\t{old[k]}\n')
    if a.check:
        old = dict(l.rstrip('\n').split('\t') for l in open(rpath) if not l.startswith('#'))
        lost = [k for k, v in now.items() if old.get(k) == 'pass' and v != 'pass']
        gained = [k for k, v in now.items() if old.get(k, 'pass') != 'pass' and v == 'pass']
        for k in lost:
            print(f'LOST {k}: {now[k]}')
        for k in gained:
            print(f'GAINED {k}: passes now, rerun with --bless')
        if lost or gained:
            sys.exit(1)


if __name__ == '__main__':
    main()

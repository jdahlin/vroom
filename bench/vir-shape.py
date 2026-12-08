#!/usr/bin/env python3
"""
Shape tests of the VIR builder's passes (doc/PLAN-vir-passes.md V0): C in, the
function's VIR after canon (-fvir-dump-after=canon) checked, with the
verifier after every pass (-fvir-passes=verify).

A test, src/test/vir-shape/NAME.c (or .cpp), says in comments at its top:
  // ROW: NAME          the row of codegen/vir/pass-table.cpp whose effect it shows: the
                        checks must hold, and must not all hold with -fvir-passes=-NAME
                        (`none`: a regression test that only has to compile and match)
  // TARGETS: a64 x64   where it runs (default both: aarch64-linux-gnu, x86_64-linux-gnu)
  // LEVEL: -O3         (default -O2)
  // PASSES: ITEMS      more -fvir-passes items (e.g. -condition-merge)
  // FLAGS: FLAGS      more vpp flags for every compile of the test (e.g. -g)
  // WITHOUT: FLAGS    vpp flags (e.g. -fno-strict-aliasing) under which the checks must NOT all
                        hold: the test shows what the option gives
  // STAGE: ROW         the function is read after this row (default canon: a row ported to
                        VIR runs after canon, so its test names it, which also reads the
                        function as the later rows leave it out); AFTER: ROW is the same
  // CHECK: F: RE       some line of function F's VIR matches RE (Python re.search)
  // CHECK-NEXT: F: RE  the line right after the previous CHECK's (or CHECK-NEXT's) match
  // CHECK-NOT: F: RE   no line of F's VIR matches
  // COUNT: F: RE: N    exactly N lines of F's VIR match
The port of a row to VIR replaces its test here with .vir tests of the pass
(src/test/vir/pass/NAME); until then this is its reference.

  bench/vir-shape.py [-v] [--bin-dir DIR] [PAT]
"""
import argparse, os, re, subprocess, sys
from concurrent.futures import ThreadPoolExecutor
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from hostenv import BUILD

R = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
D = f'{R}/src/test/vir-shape'
TRIPLES = {'a64': 'aarch64-linux-gnu', 'x64': 'x86_64-linux-gnu'}


def directives(text):
    d = {'row': None, 'targets': ['a64', 'x64'], 'level': '-O2', 'passes': [], 'stage': 'canon', 'checks': [], 'without': [], 'flags': []}
    for line in text.splitlines():
        m = re.match(r'\s*//\s*([A-Z-]+):\s*(.*?)\s*$', line)
        if not m:
            continue
        k, v = m[1], m[2]
        if k == 'ROW':
            d['row'] = v
        elif k == 'TARGETS':
            d['targets'] = v.split()
        elif k == 'LEVEL':
            d['level'] = v
        elif k in ('STAGE', 'AFTER'):
            d['stage'] = v
        elif k == 'FLAGS':
            d['flags'] += v.split()
        elif k == 'WITHOUT':
            d['without'] += v.split()
        elif k == 'PASSES':
            d['passes'] += v.split(',')
        elif k in ('CHECK', 'CHECK-NEXT', 'CHECK-NOT', 'COUNT'):
            fn, rest = v.split(':', 1)
            n = None
            if k == 'COUNT':
                rest, n = rest.rsplit(':', 1)
                n = int(n)
            d['checks'].append((k, fn.strip(), rest.strip(), n))
    return d


def functions(stderr):
    out = {}
    for m in re.finditer(r'^; function (\S+) after \S+\n(.*?)^\}\n', stderr, re.M | re.S):
        out[m[1]] = m[2].splitlines()
    return out


def compile_(a, src, triple, level, items, stage='canon', flags=()):
    p = subprocess.run([f'{a.bin}/vpp', f'--target={triple}', level, '-w',
                        f'-I{R}/src/test/rt/include', f'-fvir-dump-after={stage}', *flags,
                        '-fvir-passes=' + ','.join(items), '-S', '-o', '/dev/null', src],
                       capture_output=True, text=True, errors='replace', timeout=120)
    return p.returncode, p.stderr


def failed_checks(d, fns):
    bad = []
    last = {}                   # function: the line the last CHECK matched (CHECK-NEXT reads it)
    for kind, fn, rx, n in d['checks']:
        lines = fns.get(fn)
        if lines is None:
            bad.append(f'{fn}: no VIR for it')
            continue
        hits = sum(1 for l in lines if re.search(rx, l))
        if kind == 'CHECK':
            last[fn] = next((i for i, l in enumerate(lines) if re.search(rx, l)), None)
        if kind == 'CHECK-NEXT':
            i = last.get(fn)
            if i is None or i + 1 >= len(lines) or not re.search(rx, lines[i + 1]):
                bad.append(f'CHECK-NEXT {fn}: {rx}')
                last[fn] = None
            else:
                last[fn] = i + 1
        elif kind == 'CHECK' and not hits:
            bad.append(f'CHECK {fn}: {rx}')
        elif kind == 'CHECK-NOT' and hits:
            bad.append(f'CHECK-NOT {fn}: {rx} ({hits} lines)')
        elif kind == 'COUNT' and hits != n:
            bad.append(f'COUNT {fn}: {rx}: {hits}, not {n}')
    return bad


def one(a, name):
    src = f'{D}/{name}'
    d = directives(open(src).read())
    msgs = []
    if not d['row'] or not d['checks']:
        return name, ['no ROW or no CHECK']
    for t in d['targets']:
        triple = TRIPLES[t]
        rc, err = compile_(a, src, triple, d['level'], ['verify'] + d['passes'], d['stage'], d['flags'])
        if rc or 'vir-verify' in err:
            msgs.append(f'{t}: does not compile cleanly:\n' + '\n'.join(
                l for l in err.splitlines() if not l.startswith((';', ' ', 'b', 'v', 'func', 'sig', 'extern', 'target', '}', 'asm')))[-1500:])
            continue
        bad = failed_checks(d, functions(err))
        if bad:
            msgs.append(f'{t}: ' + '; '.join(bad))
            if a.v:
                msgs.append(err)
            continue
        if d['without']:
            rc, err = compile_(a, src, triple, d['level'], ['verify'] + d['passes'], d['stage'], d['flags'] + d['without'])
            if rc or 'vir-verify' in err:
                msgs.append(f'{t}: does not compile cleanly with {" ".join(d["without"])}')
            elif not failed_checks(d, functions(err)):
                msgs.append(f'{t}: the checks hold with {" ".join(d["without"])} too: they do not show it')
        if d['row'] != 'none':
            rc, err = compile_(a, src, triple, d['level'], ['verify', '-' + d['row']] + d['passes'], d['stage'], d['flags'])
            if rc or 'vir-verify' in err:
                # (a broken pipeline is no evidence that the row changes the shape)
                msgs.append(f'{t}: does not compile cleanly with -fvir-passes=-{d["row"]}')
            elif not failed_checks(d, functions(err)):
                msgs.append(f'{t}: the checks hold with -fvir-passes=-{d["row"]} too: they do not show the row')
    return name, msgs


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--bin-dir', default=os.environ.get('VCC_BIN', BUILD))
    ap.add_argument('-j', type=int, default=6)
    ap.add_argument('-v', action='store_true')
    ap.add_argument('pat', nargs='?')
    a = ap.parse_args()
    a.bin = os.path.abspath(a.bin_dir)
    names = sorted(f for f in os.listdir(D) if f.endswith(('.c', '.cpp')) and (not a.pat or a.pat in f))
    bad = 0
    with ThreadPoolExecutor(a.j) as ex:
        for name, msgs in ex.map(lambda n: one(a, n), names):
            if msgs:
                bad += 1
                print(f'FAIL {name}')
                for m in msgs:
                    print('  ' + m)
    print(f'vir-shape: {len(names) - bad}/{len(names)} passed')
    return int(bad != 0)


if __name__ == '__main__':
    sys.exit(main())

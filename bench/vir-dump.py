#!/usr/bin/env python3
"""
Functions of the C suites dumped as VIR units (-fvir-dump-after=PASS,
doc/PLAN-vir-passes.md P0) and read back by virtest: each dumped unit must
parse, verify and print again identically.

  bench/vir-dump.py [-j N] [-O L] [--after PASS] [--target T] [--save DIR] [-v] [PAT]

  --after PASS   the row to dump after (default canon, the last one)
  --target T     aarch64-linux-gnu (default) or x86_64-linux-gnu
  --save DIR     keep every unit as DIR/TEST.FUNCTION.vir (virtest --equiv's corpus)
  -v             the virtest output of each failure

Inputs: src/test/vcc, gcc-torture, tcc-tests2 and c90 (*.c).  A TU vpp
rejects is skipped (other harnesses report those); a failure is a unit
virtest rejects.
"""
import argparse, os, re, subprocess, sys, tempfile
from concurrent.futures import ThreadPoolExecutor
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from hostenv import BUILD, llvm

R = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SUITES = ['vcc', 'gcc-torture', 'tcc-tests2', 'c90']
RES = subprocess.run([llvm('clang'), '-print-resource-dir'], capture_output=True,
                     text=True).stdout.strip() + '/include'
# the suites' flags (bench/vcc-ctests.py): the test runtime's headers, gcc's leniency for old code
FLAGS = ['-nostdinc', '-I', f'{R}/src/test/rt/include', '-isystem', RES, '-fno-PIE',
         '-w', '-Wno-error=implicit-function-declaration', '-Wno-error=implicit-int',
         '-Wno-error=int-conversion', '-Wno-error=incompatible-pointer-types',
         '-Wno-error=return-type', '-Wno-error=incompatible-function-pointer-types',
         '-fno-strict-aliasing', '-ffp-contract=off']


def sources(pat):
    out = []
    for s in SUITES:
        for root, _, files in os.walk(f'{R}/src/test/{s}'):
            for f in files:
                p = os.path.join(root, f)
                if f.endswith('.c') and (not pat or pat in p):
                    out.append(p)
    return sorted(out)


def units(stderr):
    """(function, unit text) of each '; function F after P' block"""
    parts = re.split(r'^; function (\S+) after \S+\n', stderr, flags=re.M)
    for k in range(1, len(parts), 2):
        text = parts[k + 1]
        m = re.search(r'^\}\n', text, re.M)      # the function ends the unit
        yield parts[k], text[:m.end()] if m else text


def one(a, src):
    rel = os.path.relpath(src, f'{R}/src/test')
    p = subprocess.run([f'{a.bin}/vpp', f'--target={a.target}', f'-O{a.O}'] + FLAGS +
                       [f'-fvir-dump-after={a.after}', '-S', '-o', '/dev/null', src],
                       capture_output=True, text=True, errors='replace', timeout=120)
    if p.returncode:
        return rel, 0, [], True
    bad = []
    n = 0
    for fn, text in units(p.stderr):
        n += 1
        # (in the save directory: os.replace does not cross file systems)
        with tempfile.NamedTemporaryFile('w', suffix='.vir', delete=False, dir=a.save) as f:
            f.write(text)
        v = subprocess.run([f'{a.bin}/virtest', f.name], capture_output=True, text=True,
                           errors='replace', timeout=60)
        if a.save:
            name = re.sub(r'[^A-Za-z0-9_.-]', '_', f'{rel}.{fn}')
            os.replace(f.name, f'{a.save}/{name}.vir')
        else:
            os.unlink(f.name)
        if v.returncode:
            bad.append((fn, (v.stdout + v.stderr)[-2000:]))
    return rel, n, bad, False


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('-j', type=int, default=6)
    ap.add_argument('-O', default='2')
    ap.add_argument('--after', default='canon')
    ap.add_argument('--target', default='aarch64-linux-gnu')
    ap.add_argument('--save')
    ap.add_argument('--bin-dir', default=os.environ.get('VCC_BIN', BUILD))
    ap.add_argument('-v', action='store_true')
    ap.add_argument('pat', nargs='?')
    a = ap.parse_args()
    a.bin = os.path.abspath(a.bin_dir)
    if a.save:
        os.makedirs(a.save, exist_ok=True)
    srcs = sources(a.pat)
    total = failed = skipped = 0
    with ThreadPoolExecutor(a.j) as ex:
        for rel, n, bad, skip in ex.map(lambda s: one(a, s), srcs):
            total += n
            skipped += skip
            for fn, out in bad:
                failed += 1
                print(f'FAIL {rel} {fn}')
                if a.v:
                    print(out)
    print(f'vir-dump: {len(srcs)} TUs ({skipped} not compiled), {total} functions, '
          f'{failed} not read back')
    if not total:
        print('vir-dump: no function was dumped and read back')
        return 1
    return 1 if failed else 0


if __name__ == '__main__':
    sys.exit(main())

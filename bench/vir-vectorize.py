#!/usr/bin/env python3
"""src/test/vectorize: C in, VIR checked.  Each file's header lists functions
as VECTOR, SCALAR or XFAIL (see basic.c); every file is compiled at -O3 for
x86-64 and arm64.  [--bin-dir DIR]"""
import argparse, glob, os, re, subprocess, sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
TARGETS = ('x86_64-linux-gnu', 'aarch64-linux-gnu')


def vector_functions(vpp, path, target):
    """{function: whether its -fvir-dump has a vector type}"""
    p = subprocess.run([vpp, '--target=' + target, '-O3', '-fvir-dump', '-S', path, '-o', os.devnull],
                       capture_output=True, text=True)
    if p.returncode:
        sys.exit(f'{path} ({target}):\n{p.stderr}')
    found, name = {}, None
    for line in p.stderr.splitlines():
        if line.startswith('; '):
            name = line[2:]
            found[name] = False
        elif name and re.search(r'\b[if]\d+x\d+\b', line):
            found[name] = True
    return found


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--bin-dir', default=os.environ.get('VCC_BIN') or os.path.join(ROOT, 'build', 'linux', 'src'))
    vpp = os.path.join(ap.parse_args().bin_dir, 'vpp')
    checks, bad = 0, 0
    for path in sorted(glob.glob(os.path.join(ROOT, 'src', 'test', 'vectorize', '*.c'))):
        want = re.findall(r'^ \* (VECTOR|SCALAR|XFAIL): (\w+)$', open(path).read(), re.M)
        for target in TARGETS:
            found = vector_functions(vpp, path, target)
            for kind, name in want:
                checks += 1
                if name not in found:
                    why = 'no VIR for it'
                elif found[name] != (kind == 'VECTOR'):
                    why = {'VECTOR': 'not vectorized', 'SCALAR': 'vectorized',
                           'XFAIL': 'XPASS: change the line to VECTOR'}[kind]
                else:
                    continue
                bad += 1
                print(f'{os.path.relpath(path, ROOT)}: {name} ({target}): {why}')
    print(f'vir-vectorize: {checks - bad}/{checks} as expected')
    return 1 if bad or not checks else 0


if __name__ == '__main__':
    sys.exit(main())

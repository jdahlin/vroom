#!/usr/bin/env python3
"""
bench/build/header-units.py: -fcxx-header-units (doc/PLAN-header-units.md HU1)
changes nothing a translation unit sees: every TU of a build is preprocessed
in one vpp --batch process (threads, one shared unit cache) with and without
the option, and its phase-7 tokens (-fcxx-dump=tokens: kinds, spellings,
locations, spelling locations, flags) must be byte-identical.

  bench/build/header-units.py BUILD_DIR [-j N] [--dump tokens|preprocessed]
      [--rounds N] [--match TEXT] [--sample N] [-v]

--rounds N runs the unit side N times over the jobs in one process (the
first round records, later ones replay); the report counts TUs that differ.
"""
import argparse
import hashlib
import importlib.util
import os
import subprocess
import sys
import tempfile
import time

B = os.path.dirname(os.path.abspath(__file__))
spec = importlib.util.spec_from_file_location('tu_overlap', os.path.join(B, 'tu-overlap.py'))
ov = importlib.util.module_from_spec(spec)
spec.loader.exec_module(ov)


HASH = False


def batch(vpp, jobs, extra, out, j, rounds):
    with open(os.path.join(out, 'jobs'), 'w') as f:
        for r in range(rounds):
            for cwd, args, src in jobs:
                f.write('\x1f'.join(['x.i'] + args + extra + [src]) + '\n')
    env = dict(os.environ, VPP_BATCH_OUT=out, VPP_UNIT_STATS='1')
    if HASH:
        env['VPP_BATCH_HASH'] = '1'
    t0 = time.time()
    p = subprocess.run([vpp, '--batch', os.path.join(out, 'jobs'), '-j', str(j), '-C', jobs[0][0]],
                       env=env, capture_output=True, text=True)
    return time.time() - t0, p


def main():
    ap = argparse.ArgumentParser(description=__doc__.split('\n\n')[0])
    ap.add_argument('db')
    ap.add_argument('-j', type=int, default=6)
    ap.add_argument('--dump', default='tokens')
    ap.add_argument('--rounds', type=int, default=2)
    ap.add_argument('--match')
    ap.add_argument('--sample', type=int, default=0)
    ap.add_argument('--hash', action='store_true',
                    help='keep only a hash of each output (big builds: Skia)')
    ap.add_argument('-v', action='store_true')
    ap.add_argument('--out-dir', default=os.path.join(os.path.dirname(os.path.dirname(B)), 'build', 'header-units'),
                    help='where the outputs go (V8 token dumps are ~300 MB each: not tmpfs)')
    a = ap.parse_args()
    global HASH
    HASH = a.hash
    entries = [e for e in ov.load_compdb(a.db)
               if os.path.splitext(e['file'])[1] in ov.SOURCE_EXT]
    if a.match:
        entries = [e for e in entries if a.match in e['file']]
    if a.sample and len(entries) > a.sample:
        step = len(entries) / a.sample
        entries = [entries[int(i * step)] for i in range(a.sample)]
    jobs = []
    for e in entries:
        cmd, _ = ov.pp_command(ov.split_command(e), e['file'], 'clang')
        jobs.append((e['directory'], cmd[1:-5], os.path.join(e['directory'], e['file'])))
    if len({j[0] for j in jobs}) > 1:
        sys.exit('jobs in several directories: not supported yet')
    extra = ['-fsyntax-only', '-fcxx-dump=' + a.dump]
    os.makedirs(a.out_dir, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=a.out_dir) as plain, \
            tempfile.TemporaryDirectory(dir=a.out_dir) as units:
        t_plain, p0 = batch(ov.VPP, jobs, extra, plain, a.j, 1)
        t_units, p1 = batch(ov.VPP, jobs, extra + ['-fcxx-header-units'], units, a.j, a.rounds)
        n = len(jobs)
        differ = []
        for r in range(a.rounds):
            for k in range(n):
                with open(os.path.join(plain, f'{k}.out'), 'rb') as f:
                    x = f.read()
                with open(os.path.join(units, f'{r * n + k}.out'), 'rb') as f:
                    y = f.read()
                if x != y:
                    differ.append((r, jobs[k][2], len(x), len(y)))
        if p0.returncode or p1.returncode:
            print(f'  vpp --batch exited {p0.returncode} / {p1.returncode}: '
                  f'{(p0.stderr + p1.stderr)[-300:]}')
        print(f'{n} TUs, dump={a.dump}: without units {t_plain:.2f} s; with units, '
              f'{a.rounds} rounds, {t_units:.2f} s ({t_units / a.rounds:.2f} s a round)')
        print(f'  outputs that differ: {len(differ)} of {n * a.rounds}')
        for line in p1.stderr.splitlines():
            if line.startswith('header units:'):
                print('  ' + line)
        for r, src, lx, ly in differ[:20]:
            print(f'    round {r}: {src} ({lx} vs {ly} bytes)')
        if differ and a.v:
            r, src, _, _ = differ[0]
            k = [j[2] for j in jobs].index(src)
            subprocess.run(['diff', os.path.join(plain, f'{k}.out'),
                            os.path.join(units, f'{r * n + k}.out')])
        sys.exit(1 if differ else 0)


if __name__ == '__main__':
    main()

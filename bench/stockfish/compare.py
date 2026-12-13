#!/usr/bin/env python3
"""
bench/stockfish/compare.py: Stockfish's run time with vcc at several git refs
and with clang++, measured in turns on one machine (CI's stockfish-bench
workflow; on a quiet host also by hand).

For each ref, vcc is built in a worktree of its own (build/sf-compare/REF),
Stockfish by bench/stockfish/run.py with that vcc (whose node count check must
pass), and the executable kept.  Then every executable runs `bench 16 1 DEPTH
default depth` ROUNDS times, in turns (one of each per round, so that a change
in the machine's speed hits all alike); per executable the median CPU time,
wall time and nodes per second are printed as a Markdown table, also into
$GITHUB_STEP_SUMMARY when set.

  bench/stockfish/compare.py [--arch avx2] [-O 3] [--depth 13] [--rounds 7] REF...

Needs work/stockfish with its networks (see run.py's header).
"""
import argparse
import os
import re
import resource
import shutil
import statistics
import subprocess
import sys
import time

B = os.path.dirname(os.path.abspath(__file__))
R = os.path.dirname(os.path.dirname(B))
SRC = os.path.join(R, 'work', 'stockfish', 'src')
OUT = os.path.join(R, 'build', 'sf-compare')
NPS = re.compile(r'^Nodes/second\s*:\s*(\d+)', re.M)
NODES = re.compile(r'^Nodes searched\s*:\s*(\d+)', re.M)


def sh(cmd, cwd=R):
    print('+ ' + ' '.join(cmd), flush=True)
    subprocess.run(cmd, cwd=cwd, check=True)


def vcc_at(index, ref, jobs):
    """vcc's bin directory built at ref, in a tree of its own (the index keeps refs whose
    names differ only in punctuation apart)"""
    name = '%d-%s' % (index, re.sub(r'[^A-Za-z0-9_.-]', '_', ref))
    tree = os.path.join(OUT, 'refs', name)
    if os.path.exists(tree):
        sh(['git', 'worktree', 'remove', '--force', tree])
    sh(['git', 'worktree', 'add', '--detach', tree, ref])
    sh(['cmake', '-S', 'src', '-B', 'build/cmake/vcc', '-G', 'Ninja', '--log-level=WARNING', '-DCMAKE_C_COMPILER=clang', '-DCMAKE_CXX_COMPILER=clang++', '-DCMAKE_ASM_COMPILER=clang'], cwd=tree)
    sh(['cmake', '--build', 'build/cmake/vcc', '--target', 'vcc', '-j', str(jobs)], cwd=tree)
    return name, os.path.join(tree, 'build', 'linux', 'src')


def stockfish_with(bin_dir, arch, level):
    """(vcc's executable, clang++'s) built by run.py with the vcc in bin_dir"""
    d = os.path.join(R, 'build', 'stockfish', arch)
    vcc = os.path.join(d, 'vcc-O' + level, 'stockfish')
    # (an earlier ref's executable must not stand in for this one's when a TU fails)
    if os.path.exists(vcc):
        os.remove(vcc)
    sh([sys.executable, os.path.join(B, 'run.py'), '--arch', arch, '-O', level,
        '--bin-dir', bin_dir, '--force'])
    if not os.path.exists(vcc):
        sys.exit('stockfish: vcc at %s did not build every TU' % bin_dir)
    return vcc, os.path.join(d, 'clang-O' + level, 'stockfish')


def run_once(exe, depth):
    """(CPU seconds, wall seconds, nodes per second, nodes) of one bench"""
    before = resource.getrusage(resource.RUSAGE_CHILDREN)
    start = time.perf_counter()
    p = subprocess.run([exe, 'bench', '16', '1', str(depth), 'default', 'depth'],
                       cwd=SRC, capture_output=True, text=True, check=True)
    wall = time.perf_counter() - start
    after = resource.getrusage(resource.RUSAGE_CHILDREN)
    cpu = (after.ru_utime - before.ru_utime) + (after.ru_stime - before.ru_stime)
    text = p.stdout + p.stderr
    return cpu, wall, int(NPS.search(text).group(1)), int(NODES.search(text).group(1))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--arch', default='avx2')
    ap.add_argument('-O', dest='level', default='3')
    ap.add_argument('--depth', type=int, default=13)
    ap.add_argument('--rounds', type=int, default=7)
    ap.add_argument('-j', type=int, default=os.cpu_count() or 4)
    ap.add_argument('refs', nargs='+')
    a = ap.parse_args()
    os.makedirs(OUT, exist_ok=True)
    exes = []
    clang = None
    for index, ref in enumerate(a.refs):
        name, bin_dir = vcc_at(index, ref, a.j)
        vcc_exe, clang_exe = stockfish_with(bin_dir, a.arch, a.level)
        kept = os.path.join(OUT, 'executables', name)
        os.makedirs(os.path.dirname(kept), exist_ok=True)
        shutil.copy2(vcc_exe, kept)
        exes.append(('vcc ' + ref, kept))
        if not clang:
            clang = os.path.join(OUT, 'baseline', 'clang++')
            os.makedirs(os.path.dirname(clang), exist_ok=True)
            shutil.copy2(clang_exe, clang)
    exes.append(('clang++', clang))
    results = {label: [] for label, _ in exes}
    nodes = {}
    for r in range(a.rounds):
        for label, exe in exes:
            cpu, wall, nps, n = run_once(exe, a.depth)
            results[label].append((cpu, wall, nps))
            nodes.setdefault(label, set()).add(n)
            print(f'round {r + 1}: {label}: {cpu:.3f} s CPU, {wall:.3f} s wall, {nps} nodes/s',
                  flush=True)
    clang_cpu = statistics.median(c for c, _, _ in results['clang++'])
    lines = [f'Stockfish 17.1 bench depth {a.depth}, --arch {a.arch} -O{a.level}, '
             f'median of {a.rounds} rounds in turns',
             '',
             '| build | CPU s | wall s | nodes/s | CPU vs clang++ | nodes |',
             '|---|---|---|---|---|---|']
    for label, _ in exes:
        cpu = statistics.median(c for c, _, _ in results[label])
        wall = statistics.median(w for _, w, _ in results[label])
        nps = statistics.median(n for _, _, n in results[label])
        counts = ' '.join(str(n) for n in sorted(nodes[label]))
        lines.append(f'| {label} | {cpu:.3f} | {wall:.3f} | {nps:.0f} | '
                     f'{cpu / clang_cpu:.3f} | {counts} |')
    text = '\n'.join(lines) + '\n'
    print(text)
    summary = os.environ.get('GITHUB_STEP_SUMMARY')
    if summary:
        with open(summary, 'a') as f:
            f.write(text)
    # (every round of every build: one count)
    if len(set().union(*nodes.values())) != 1:
        sys.exit('stockfish: the builds or rounds searched different node counts')
    return 0


if __name__ == '__main__':
    sys.exit(main())

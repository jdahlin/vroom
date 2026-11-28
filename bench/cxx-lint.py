#!/usr/bin/env python3
"""cxx-lint.py: the style checks of .clang-tidy over src/, against a baseline
(doc/PLAN-cxx-style.md step C1).

  bench/cxx-lint.py [-j N] [--bless] [--report] [PATH...]

Runs clang-tidy with the checked-in .clang-tidy on every file of
compile_commands.json under PATH (default src/), headers under src/
included, and counts the unique findings per check and file.  Fails when a
count is above bench/cxx-lint-baseline.json: new code meets the style, old
code is a ratchet.  A count below the baseline is reported so that --bless
lowers it in the same commit as the fix.  --report prints the totals per
check, largest first: what is left to migrate.
"""
import argparse, collections, json, os, re, subprocess, sys

R = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SRC = f'{R}/src'
BASELINE = f'{R}/bench/cxx-lint-baseline.json'
WARNING = re.compile(r'^(?P<file>[^:\s]+):(?P<line>\d+):(?P<col>\d+): warning: .* \[(?P<checks>[a-z0-9.,-]+)\]$')


def tool(name):
    for n in (f'{name}-23', name):
        if subprocess.run(['sh', '-c', f'command -v {n}'], capture_output=True).returncode == 0:
            return n
    sys.exit(f'cxx-lint: {name} not found')


def findings(paths, jobs):
    sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
    from hostenv import BUILD
    db = f'{BUILD}/compile_commands.json'
    if not os.path.exists(db):
        subprocess.run(['make', '-C', SRC, 'compile-commands', 'VCC_UNITY='], check=True, stdout=subprocess.DEVNULL)
    files = [e['file'] for e in json.load(open(db))
             if e['file'].endswith('.cpp') and any(e['file'].startswith(os.path.abspath(p).rstrip('/') + '/') for p in paths)]
    out = subprocess.run([tool('run-clang-tidy'), '-p', BUILD, '-j', str(jobs), '-quiet',
                          '-clang-tidy-binary', tool('clang-tidy'), '-header-filter', '.*', *files],
                         cwd=R, capture_output=True, text=True).stdout
    seen = set()
    counts = collections.Counter()
    for line in out.splitlines():
        m = WARNING.match(line.strip())
        if not m:
            continue
        real = os.path.realpath(os.path.join(SRC, m['file']))
        if os.path.relpath(real, SRC).startswith('..'):
            continue  # a system or generated header
        path = os.path.relpath(real, R)
        for check in m['checks'].split(','):
            key = (check, path, m['line'], m['col'])
            if key not in seen:
                seen.add(key)
                counts[(check, path)] += 1
    return counts


def main():
    ap = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    ap.add_argument('paths', nargs='*')
    ap.add_argument('-j', '--jobs', type=int, default=os.cpu_count())
    ap.add_argument('--bless', action='store_true')
    ap.add_argument('--report', action='store_true')
    args = ap.parse_args()
    counts = findings(args.paths or [SRC], args.jobs)
    table = collections.defaultdict(dict)
    for (check, path), n in sorted(counts.items()):
        table[check][path] = n
    if args.report:
        totals = sorted(((sum(v.values()), c, len(v)) for c, v in table.items()), reverse=True)
        for n, c, files in totals:
            print(f'{n:8} {c} ({files} files)')
        print(f'{sum(t[0] for t in totals):8} in all')
    if args.bless:
        with open(BASELINE, 'w') as f:
            json.dump(table, f, indent=1, sort_keys=True)
            f.write('\n')
        print(f'cxx-lint: {BASELINE} written, {sum(counts.values())} findings')
        return
    base = json.load(open(BASELINE)) if os.path.exists(BASELINE) else {}
    worse, better = [], 0
    for check, files in table.items():
        for path, n in files.items():
            was = base.get(check, {}).get(path, 0)
            if n > was:
                worse.append(f'{path}: {check}: {n} (baseline {was})')
    for check, files in base.items():
        for path, was in files.items():
            if table.get(check, {}).get(path, 0) < was:
                better += 1
    for w in worse:
        print(w)
    if better:
        print(f'cxx-lint: {better} counts below the baseline: --bless lowers them')
    if worse:
        sys.exit(f'cxx-lint: {len(worse)} counts above the baseline')
    print(f'cxx-lint: {sum(counts.values())} findings, none above the baseline')


if __name__ == '__main__':
    main()

#!/usr/bin/env python3
"""cxx-lint.py: the style checks of .clang-tidy over src/, against a baseline
(doc/PLAN-cxx-style.md step C1).

  bench/cxx-lint.py [-j N] [--bless] [--report] [PATH...]

PATH is a directory or a .cpp file (the pre-commit hook cxx-lint passes the
staged ones; a count below the baseline is then expected and not reported).

Runs clang-tidy with the checked-in .clang-tidy on every file of
compile_commands.json under PATH (default src/), headers under src/
included, and counts the unique findings per check and file.  Fails when a
count is above bench/cxx-lint-baseline.json: new code meets the style, old
code is a ratchet.  A count below the baseline is reported so that --bless
lowers it in the same commit as the fix.  --report prints the totals per
check, largest first: what is left to migrate.
"""
import argparse, collections, json, os, re, subprocess, sys, tempfile

R = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SRC = f'{R}/src'
BASELINE = f'{R}/bench/cxx-lint-baseline.json'
CONFIG = f'{R}/.clang-tidy'
WARNING = re.compile(r'^(?P<file>[^:\s]+):(?P<line>\d+):(?P<col>\d+): warning: .* \[(?P<checks>[a-z0-9.,-]+)\]$')


def tool(name):
    for n in (f'{name}-23', name):
        if subprocess.run(['sh', '-c', f'command -v {n}'], capture_output=True).returncode == 0:
            return n
    sys.exit(f'cxx-lint: {name} not found')


def load_baseline():
    if not os.path.exists(BASELINE):
        return {}
    with open(BASELINE) as f:
        return json.load(f)


def custom_tidy():
    """clang-tidy with the custom checks on (run-clang-tidy cannot pass the flag)."""
    path = f'{R}/build/cxx-lint/clang-tidy'
    os.makedirs(os.path.dirname(path), exist_ok=True)
    real = subprocess.run(['sh', '-c', f'command -v {tool("clang-tidy")}'], capture_output=True, text=True).stdout.strip()
    with open(path, 'w') as f:
        f.write(f'#!/bin/sh\nexec {real} --experimental-custom-checks "$@"\n')
    os.chmod(path, 0o755)
    return path


# checks clang-tidy cannot express: a vcc-rewrite rule's edits are the findings
REWRITE_CHECKS = {'vcc-struct-spelling': 'struct-spelling'}


def own_checks(checks):
    """The REWRITE_CHECKS to run: those asked for, else those the baseline has."""
    if checks:
        return [c for c in checks.split(',') if c in REWRITE_CHECKS]
    return [c for c in load_baseline() if c in REWRITE_CHECKS]


def rewrite_findings(check, files, build, jobs):
    from concurrent.futures import ThreadPoolExecutor
    binary = f'{R}/build/refactor/vcc-rewrite'
    if not os.path.exists(binary):
        subprocess.run([f'{SRC}/tools/refactor/build.sh'], check=True)
    rule = REWRITE_CHECKS[check]
    edits, vetoes = set(), set()
    with tempfile.TemporaryDirectory() as d:
        def one(item):
            i, path = item
            out = subprocess.run([binary, rule, '-p', build, f'--export-fixes={d}/{i}.yaml', '--header-filter=.*', path],
                                 capture_output=True, text=True).stdout
            return [line for line in out.splitlines() if line.startswith('VETO ')]

        with ThreadPoolExecutor(jobs) as pool:
            for lines in pool.map(one, enumerate(files)):
                for line in lines:
                    _, path, offset = line.rsplit(' ', 2)
                    vetoes.add((os.path.realpath(os.path.join(SRC, path)), int(offset)))
        import yaml
        for name in os.listdir(d):
            with open(f'{d}/{name}') as f:
                for r in (yaml.safe_load(f) or {}).get('Replacements', []):
                    path = os.path.realpath(os.path.join(SRC, r['FilePath']))
                    rel = os.path.relpath(path, SRC)
                    if not rel.startswith(('..', 'test/', 'headers/', 'runtime/')):
                        edits.add((path, r['Offset']))
    return collections.Counter((check, os.path.relpath(path, R)) for path, _ in edits - vetoes)


# where each finding is, for the message of a count above the baseline
LOCATIONS = {}


def findings(paths, jobs, checks=None):
    sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
    from hostenv import BUILD
    db = f'{BUILD}/compile_commands.json'
    if not os.path.exists(db):
        from hostenv import cmake_build
        if cmake_build(['compile-commands'], BUILD, unity=False, stdout=subprocess.DEVNULL):
            sys.exit('cxx-lint: compile-commands failed')
    def wanted(name):
        for p in paths:
            p = os.path.abspath(p)
            if name == p or name.startswith(p.rstrip('/') + '/'):
                return True
        return False

    files = [e['file'] for e in json.load(open(db)) if e['file'].endswith('.cpp') and wanted(e['file'])]
    if not files:
        return collections.Counter()
    # the checked-in .clang-tidy (its custom checks too), or only CHECKS of it
    cmd = [tool('run-clang-tidy'), '-p', BUILD, '-j', str(jobs), '-quiet', '-clang-tidy-binary', custom_tidy(),
           '-header-filter', '.*', '-config-file', CONFIG, '-allow-no-checks']
    if checks:
        cmd += ['-checks=-*,' + ','.join(c for c in checks.split(',') if not c.startswith('vcc-'))]
    out = subprocess.run(cmd + files, cwd=R, capture_output=True, text=True).stdout
    seen = set()
    counts = collections.Counter()
    for name in own_checks(checks):
        counts.update(rewrite_findings(name, files, BUILD, jobs))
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
                LOCATIONS.setdefault((check, path), []).append(f"{m['line']}:{m['col']}")
    return counts


def main():
    ap = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    ap.add_argument('paths', nargs='*')
    ap.add_argument('-j', '--jobs', type=int, default=os.cpu_count())
    ap.add_argument('--bless', action='store_true')
    ap.add_argument('--report', action='store_true')
    ap.add_argument('--checks', help='only these checks (comma separated); --bless then rewrites only theirs')
    args = ap.parse_args()
    counts = findings(args.paths or [SRC], args.jobs, args.checks)
    table = collections.defaultdict(dict)
    for (check, path), n in sorted(counts.items()):
        table[check][path] = n
    if args.report:
        totals = sorted(((sum(v.values()), c, len(v)) for c, v in table.items()), reverse=True)
        for n, c, files in totals:
            print(f'{n:8} {c} ({files} files)')
        print(f'{sum(t[0] for t in totals):8} in all')
    if args.bless:
        out = dict(table)
        if args.checks:
            # the other checks' counts as they were
            old = load_baseline()
            mine = set(args.checks.split(','))
            out = {c: v for c, v in old.items() if not any(c == m or c.startswith(m.rstrip('*')) for m in mine)}
            out.update(table)
        with open(BASELINE, 'w') as f:
            json.dump(out, f, indent=1, sort_keys=True)
            f.write('\n')
        print(f'cxx-lint: {BASELINE} written, {sum(counts.values())} findings')
        return
    base = load_baseline()
    if args.checks:
        mine = set(args.checks.split(','))
        base = {c: v for c, v in base.items() if any(c == m or c.startswith(m.rstrip('*')) for m in mine)}
    worse, better = [], 0
    for check, files in table.items():
        for path, n in files.items():
            was = base.get(check, {}).get(path, 0)
            if n > was:
                worse.append(f'{path}: {check}: {n} (baseline {was}) at '
                             + ' '.join(LOCATIONS.get((check, path), [])))
    for check, files in base.items():
        for path, was in files.items():
            if table.get(check, {}).get(path, 0) < was:
                better += 1
    for w in worse:
        print(w)
    if better and not any(p.endswith('.cpp') for p in args.paths):
        print(f'cxx-lint: {better} counts below the baseline: --bless lowers them')
    if worse:
        sys.exit(f'cxx-lint: {len(worse)} counts above the baseline')
    print(f'cxx-lint: {sum(counts.values())} findings, none above the baseline')


if __name__ == '__main__':
    main()

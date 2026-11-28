#!/usr/bin/env python3
"""refactor.py: run one mechanical rewrite over part of the tree and prove it
changed nothing it should not (doc/RESEARCH-refactoring-tools.md section 4).

  bench/refactor.py tidy CHECKS [PATH...] [--headers RE] [--options K=V,...]
                    [-j N] [--modes M,...] [--no-check] [--commit]
  bench/refactor.py check [--modes M,...] [-j N] [--rename-map FILE]

`tidy` runs the clang-tidy checks CHECKS (comma separated, as -checks) with
their fix-its on the files under PATH (default src/) from
compile_commands.json, edits in headers matching --headers (default: none)
included.  The edits of all TUs are merged by clang-apply-replacements, so a
header seen from many files is edited once, then the changed lines are
formatted with the pinned clang-format.  Findings without a fix-it are
listed for hand work.

Before any edit the tree must be clean; HEAD is built into
build/refactor/base.  After the edits `check` runs:
  1. make vcc (the unity build) and make cplusplus-check;
  2. the symbols each binary defines are the base's: a rewrite that renames
     nothing must not change one.  For a rename the map old -> new (written
     by `tidy` from its own edits, or --rename-map: "old new" per line) is
     applied to the base's demangled names first, so what is left is a name
     the rename changed by accident, such as one a ## macro builds;
  3. bench/vcc-same.py --base build/refactor/base: every output byte-identical;
  4. bench/vcc-ctests.py --suite vcc.
--commit commits the result with this command line in the message, so after
a rebase the commit is made again by rerunning it, not merged.
"""
import argparse, json, os, re, shlex, shutil, subprocess, sys, tempfile

R = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SRC = f'{R}/src'
WORK = f'{R}/build/refactor'
BASE = f'{WORK}/base'
DB = f'{R}/compile_commands.json'
BINARIES = ['vpp', 'vccd', 'vlink', 'vasm', 'virtest', 'viralloc', 'lextest']


def tool(name):
    for n in (f'{name}-23', name):
        if shutil.which(n):
            return n
    sys.exit(f'refactor: {name} not found')


def run(argv, **kw):
    print('+', ' '.join(shlex.quote(a) for a in argv), flush=True)
    return subprocess.run(argv, **kw)


def must(argv, **kw):
    r = run(argv, **kw)
    if r.returncode:
        sys.exit(f'refactor: failed: {argv[0]} (exit {r.returncode})')
    return r


def changed_files():
    out = subprocess.run(['git', 'status', '--porcelain', '--untracked-files=no'], cwd=R,
                         capture_output=True, text=True, check=True).stdout
    return [l[3:] for l in out.splitlines()]


def make(out, jobs, target='vcc'):
    must(['make', '-C', SRC, f'-j{jobs}', target, f'OUT={out}'], stdout=subprocess.DEVNULL)


def symbols(bindir):
    """Defined symbols per binary, demangled, without addresses."""
    nm = tool('llvm-nm')
    result = {}
    for b in BINARIES:
        path = f'{bindir}/{b}'
        if not os.path.exists(path):
            continue
        out = subprocess.run([nm, '--defined-only', '-C', '-j', path], capture_output=True,
                             text=True).stdout
        result[b] = set(out.splitlines())
    return result


def apply_map(names, mapping):
    if not mapping:
        return names
    rx = re.compile(r'\b(' + '|'.join(map(re.escape, sorted(mapping, key=len, reverse=True))) + r')\b')
    return {rx.sub(lambda m: mapping[m.group(1)], n) for n in names}


def read_map(path):
    mapping = {}
    with open(path) as f:
        for line in f:
            parts = line.split()
            if len(parts) == 2:
                mapping[parts[0]] = parts[1]
    return mapping


def check(args, mapping):
    newdir = f'{WORK}/new'
    make(newdir, args.jobs)
    must(['make', '-C', SRC, '-k', f'-j{args.jobs}', 'cplusplus-check', f'OUT={newdir}'], stdout=subprocess.DEVNULL)
    failed = []
    base_syms, new_syms = symbols(BASE), symbols(newdir)
    for b, old in base_syms.items():
        expect = apply_map(old, mapping)
        got = new_syms.get(b, set())
        lost, extra = sorted(expect - got), sorted(got - expect)
        if lost or extra:
            failed.append(f'symbols of {b}')
            print(f'refactor: {b}: {len(lost)} symbols gone, {len(extra)} new')
            for s in lost[:20]:
                print(f'  - {s}')
            for s in extra[:20]:
                print(f'  + {s}')
    same = ['python3', f'{R}/bench/vcc-same.py', '--base', BASE, '-j', str(args.jobs)]
    if args.modes:
        same += ['--modes', args.modes]
    env = dict(os.environ, VCC_BIN=newdir)
    if run(same, env=env).returncode:
        failed.append('vcc-same.py')
    if run(['python3', f'{R}/bench/vcc-ctests.py', '-j', str(args.jobs), '--suite', 'vcc'],
           env=env).returncode:
        failed.append('vcc-ctests.py')
    if failed:
        sys.exit('refactor: check failed: ' + ', '.join(failed))
    print('refactor: check passed')


def files_under(paths):
    with open(DB) as f:
        db = json.load(f)
    roots = [os.path.abspath(p) for p in paths]
    return [e['file'] for e in db if any(e['file'].startswith(r.rstrip('/') + '/') or e['file'] == r
                                         for r in roots)]


def rename_map(fixes, mapping_out):
    """old -> new for each replacement that swaps one identifier for another."""
    import yaml
    mapping, conflicts = {}, set()
    cache = {}
    for d in fixes.get('Diagnostics', []):
        if d.get('DiagnosticName') != 'readability-identifier-naming':
            continue
        for rep in d.get('DiagnosticMessage', {}).get('Replacements', []):
            path = os.path.join(SRC, rep['FilePath'])
            if path not in cache:
                with open(path, 'rb') as f:
                    cache[path] = f.read()
            old = cache[path][rep['Offset']:rep['Offset'] + rep['Length']].decode()
            new = rep['ReplacementText']
            if old == new or not re.fullmatch(r'\w+', old) or not re.fullmatch(r'\w+', new):
                continue
            if mapping.get(old, new) != new:
                conflicts.add(old)
            mapping[old] = new
    for c in conflicts:
        print(f'refactor: {c} is renamed two ways; left out of the map')
        del mapping[c]
    with open(mapping_out, 'w') as f:
        for k in sorted(mapping):
            f.write(f'{k} {mapping[k]}\n')
    return mapping


def tidy(args):
    if changed_files():
        sys.exit('refactor: the tree has uncommitted changes: commit or set them aside first')
    if not os.path.exists(DB):
        must(['make', '-C', SRC, 'compile-commands'])
    files = files_under(args.paths or [SRC])
    if not files:
        sys.exit('refactor: no file of compile_commands.json under ' + ' '.join(args.paths))
    if not args.no_check:
        make(BASE, args.jobs)
    os.makedirs(WORK, exist_ok=True)
    fixdir = tempfile.mkdtemp(prefix='fixes-', dir=WORK)
    config = {'Checks': '-*,' + args.checks}
    if args.options:
        config['CheckOptions'] = dict(kv.split('=', 1) for kv in args.options.split(','))
    cmd = [tool('run-clang-tidy'), '-p', R, '-j', str(args.jobs), '-quiet',
           '-clang-tidy-binary', shutil.which(tool('clang-tidy')),
           '-config', json.dumps(config), '-header-filter', args.headers or '^$',
           '-export-fixes', fixdir, *files]
    r = run(cmd, capture_output=True, text=True)
    report = f'{WORK}/findings.txt'
    with open(report, 'w') as f:
        f.write(r.stdout)
    # merge the TUs' fixes; the map needs the files before they change
    import yaml
    merged = {'Diagnostics': []}
    for name in os.listdir(fixdir):
        with open(os.path.join(fixdir, name)) as f:
            doc = yaml.safe_load(f) or {}
        merged['Diagnostics'] += doc.get('Diagnostics', [])
    mapping = rename_map(merged, f'{WORK}/rename-map.txt')
    without_fix = sum(1 for d in merged['Diagnostics']
                      if not d.get('DiagnosticMessage', {}).get('Replacements'))
    must([tool('clang-apply-replacements'), '-remove-change-desc-files', fixdir])
    shutil.rmtree(fixdir, ignore_errors=True)
    touched = changed_files()
    print(f'refactor: {len(touched)} files changed, {len(merged["Diagnostics"])} findings, '
          f'{without_fix} without a fix-it (all findings: {report}), '
          f'{len(mapping)} renames ({WORK}/rename-map.txt)')
    if touched:
        if shutil.which('pre-commit'):
            run(['pre-commit', 'run', 'clang-format', '--files', *touched], cwd=R,
                stdout=subprocess.DEVNULL)
        else:
            run([tool('git-clang-format'), '-f', '--'] + touched, cwd=R)
    if not args.no_check and touched:
        check(args, mapping)
    if args.commit and touched:
        line = 'bench/refactor.py ' + ' '.join(shlex.quote(a) for a in sys.argv[1:])
        msg = (f'refactor: clang-tidy {args.checks} on {" ".join(args.paths) or "src"}\n\n'
               f'Made by\n\n    {line}\n\nrerun it after a rebase instead of merging.  '
               f'Checked: build, symbols, vcc-same.py, vcc-ctests.py.\n')
        must(['git', 'commit', '-q', '-a', '-m', msg], cwd=R)


def main():
    ap = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    sub = ap.add_subparsers(dest='cmd', required=True)
    t = sub.add_parser('tidy')
    t.add_argument('checks')
    t.add_argument('paths', nargs='*')
    t.add_argument('--headers', help='edit headers matching this regex too (-header-filter)')
    t.add_argument('--options', help='CheckOptions as K=V,K=V')
    t.add_argument('--no-check', action='store_true')
    t.add_argument('--commit', action='store_true')
    c = sub.add_parser('check')
    c.add_argument('--rename-map')
    for p in (t, c):
        p.add_argument('-j', '--jobs', type=int, default=os.cpu_count())
        p.add_argument('--modes', help='vcc-same.py modes (default all)')
    args = ap.parse_args()
    if args.cmd == 'tidy':
        tidy(args)
    else:
        if not os.path.exists(f'{BASE}/vpp'):
            sys.exit(f'refactor: no base build in {BASE}: run tidy, or make vcc OUT={BASE} at the base')
        check(args, read_map(args.rename_map) if args.rename_map else {})


if __name__ == '__main__':
    main()

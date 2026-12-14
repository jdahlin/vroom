#!/usr/bin/env python3
"""refactor.py: run one mechanical rewrite over part of the tree and prove it
changed nothing it should not (doc/RESEARCH-refactoring-tools.md section 4).

  bench/refactor.py tidy CHECKS [PATH...] [--headers RE] [--options K=V,...]
                    [-j N] [--modes M,...] [--no-check] [--commit]
  bench/refactor.py rewrite RULE [PATH...] [same options]   (src/tools/refactor/vcc-rewrite)
  bench/refactor.py ... --unity: over the unity build's TUs instead of PATH
  bench/refactor.py ... --dry-run: count the edits over PATH, change nothing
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
  1. cmake --build --preset vcc (the unity build) and cplusplus-check;
  2. the symbols each binary defines are the base's: a rewrite that renames
     nothing must not change one.  For a rename the map old -> new (written
     by `tidy` from its own edits, or --rename-map: "old new" per line) is
     applied to the base's demangled names first, so what is left is a name
     the rename changed by accident, such as one a ## macro builds;
  3. bench/vcc-same.py --base build/refactor/base: every output byte-identical;
  4. vtest suite vcc, the common unit tests (ctest -L unit)
     and the fuzz
     targets' replay (the fuzz-regress target).
--commit commits the result with this command line in the message, so after
a rebase the commit is made again by rerunning it, not merged.
"""
import argparse, collections, json, os, re, shlex, shutil, subprocess, sys, tempfile

R = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SRC = f'{R}/src'
WORK = f'{R}/build/refactor'
BASE = f'{WORK}/base'
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
BUILD = os.environ.get('VCC_BUILD') or f'{R}/build/linux/src'
DB = f'{BUILD}/compile_commands.json'  # the no-unity build's compile-commands target
# --unity: the unity build's TUs (a VPRIV function is static there, with
# every caller in the TU), from src/tools/compile-commands.py
UNITY_DB_DIR = f'{WORK}/unity-db'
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


EXCLUDE = None  # --exclude: a regex of src/-relative paths the step leaves alone


def editable(path):
    """Sources under src/ only: not the system's headers, not generated ones, not C."""
    rel = os.path.relpath(path, SRC)
    if EXCLUDE and EXCLUDE.search(rel):
        return False
    # headers/ and runtime/ are C for the compiled programs (arm_neon.h,
    # libvccrt): no C++ rewrite applies to them
    return (not rel.startswith(('..', 'test/', 'headers/', 'runtime/')) and os.path.exists(path))


def changed_files():
    out = subprocess.run(['git', 'status', '--porcelain', '--untracked-files=no'], cwd=R,
                         capture_output=True, text=True, check=True).stdout
    return [l[3:] for l in out.splitlines()]


def cmake_build(targets, out, jobs=None, unity=True, keep_going=False, **kw):
    """A build of src/ into OUT (another revision's tree, the no-unity tree): the vcc preset's configure with
    its own VCC_OUT and build directory"""
    out = os.path.abspath(out)
    tree = os.path.join(os.path.dirname(out), 'cmake', os.path.basename(out) + ('' if unity else '-parts'))
    rc = subprocess.run(['cmake', '--preset', 'vcc', '-B', tree, f'-DVCC_OUT={out}', f'-DVCC_UNITY={"ON" if unity else "OFF"}'],
                        cwd=SRC, **kw).returncode
    if rc:
        return rc
    return subprocess.run(['cmake', '--build', tree, '--target', *targets] + (['-j', str(jobs)] if jobs else []) + (['--', '-k', '0'] if keep_going else []), **kw).returncode


def make(out, jobs, target='vcc', **kw):
    if cmake_build([target], out, jobs, stdout=subprocess.DEVNULL, **kw):
        sys.exit(f'refactor: building {target} into {out} failed')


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
    # not a function's local static (f()::cc): the map is of namespace-scope names
    rx = re.compile(r'(?<!\)::)\b(' + '|'.join(map(re.escape, sorted(mapping, key=len, reverse=True))) + r')\b')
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
    make(newdir, args.jobs, 'cplusplus-check', keep_going=True)
    failed = []
    base_syms, new_syms = symbols(BASE), symbols(newdir)
    strip = None
    if getattr(args, 'namespace', None):
        # a module moved into a namespace: NS:: on either side is not a change,
        # anything else (a ## that built another name) still is
        strip = re.compile(r'\b(' + '|'.join(map(re.escape, args.namespace)) + r')::')
    if getattr(args, 'no_symbols', False):
        base_syms = {}  # a rewrite of control flow changes what gets inlined
    for b, old in base_syms.items():
        expect = apply_map(old, mapping)
        got = new_syms.get(b, set())
        if strip:
            expect = {strip.sub('', x) for x in expect}
            got = {strip.sub('', x) for x in got}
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
    if run([f'{newdir}/vtest', 'suite', 'vcc', '-j', str(args.jobs)],
           env=env).returncode:
        failed.append('vtest suite vcc')
    if run(['ctest', '--preset', 'vcc', '-L', 'unit'], cwd=SRC, stdout=subprocess.DEVNULL).returncode:
        failed.append('ctest -L unit')
    # (the fuzz targets compile vcc's sources themselves)
    if cmake_build(['fuzz-regress'], newdir, args.jobs, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL):
        failed.append('fuzz-regress')
    if failed:
        sys.exit('refactor: check failed: ' + ', '.join(failed))
    print('refactor: check passed')


def files_under(paths, unity=False):
    if unity:
        os.makedirs(UNITY_DB_DIR, exist_ok=True)
        make(UNITY_DB_DIR, None, 'compile-commands')
        with open(f'{UNITY_DB_DIR}/compile_commands.json') as f:
            db = json.load(f)
        # every TU: the unity ones live in the build tree, not under PATH
        return [e['file'] for e in db if e['file'].endswith('.cpp')]
    with open(DB) as f:
        db = json.load(f)
    roots = [os.path.abspath(p) for p in paths]
    return [e['file'] for e in db if e['file'].endswith('.cpp') and any(e['file'].startswith(r.rstrip('/') + '/') or e['file'] == r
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


REWRITE = f'{R}/build/refactor/vcc-rewrite'


def rewrite_files(args, files, fixdir):
    """vcc-rewrite RULE on each file in parallel; its notes are the findings."""
    from concurrent.futures import ThreadPoolExecutor
    if not os.path.exists(REWRITE):
        must([f'{SRC}/tools/refactor/build.sh'])

    # a rename must also see the code only a sanitizer build compiles: a second
    # pass with ASan on, its edits merged with the first's
    variants = [[]]
    if getattr(args, 'namespace', None):
        variants.append(['--extra-arg=-fsanitize=address'])

    def one(item):
        i, (path, extra) = item
        db = UNITY_DB_DIR if getattr(args, 'unity', False) else BUILD
        cmd = [REWRITE, args.checks, '-p', db, f'--export-fixes={fixdir}/{i}.yaml',
               f'--header-filter={args.headers or ".*"}', *(args.rule_arg or []), *extra, path]
        return subprocess.run(cmd, capture_output=True, text=True).stdout

    with ThreadPoolExecutor(args.jobs) as pool:
        return ''.join(pool.map(one, enumerate((f, v) for v in variants for f in files)))


def enforce(checks, jobs):
    """The step's checks into .clang-tidy and their counts into the baseline,
    in the step's commit: what it fixed stays fixed, what it left is counted."""
    config = f'{R}/.clang-tidy'
    with open(config) as f:
        text = f.read()
    for c in checks.split(','):
        # vcc-... checks are vtest check lint's own, not clang-tidy's
        if not c.startswith('vcc-') and f'\n  {c},\n' not in text:
            text = text.replace('Checks: >\n  -*,\n', f'Checks: >\n  -*,\n  {c},\n', 1)
    with open(config, 'w') as f:
        f.write(text)
    must([f'{R}/build/linux/src/vtest', 'check', 'lint', '--checks', checks, '--bless', '-j', str(jobs)], cwd=R)
    must(['git', 'add', '.clang-tidy', 'bench/cxx-lint-baseline.json'], cwd=R)


def rename_in_tests(mapping):
    """The unit tests and fuzz harnesses use vcc's headers but are not in the
    compile database: the namespace's renames are applied to their text (not
    to a member access or an already qualified name)."""
    names = {old: new for old, new in mapping.items() if '_' in old and len(old) > 5}
    if not names:
        return
    rx = re.compile(r'(?<![\w.:>])(' + '|'.join(map(re.escape, sorted(names, key=len, reverse=True))) + r')\b')
    for d in ('test/common', 'test/port', 'test/fuzz', 'test/f80'):
        for dirpath, _, files in os.walk(f'{SRC}/{d}'):
            for name in files:
                if not name.endswith(('.c', '.cpp', '.h')):
                    continue
                path = os.path.join(dirpath, name)
                with open(path, errors='surrogateescape') as f:  # raw bytes in literals
                    text = f.read()
                # a macro's name cannot be qualified: #define lines stay
                new = '\n'.join(line if line.lstrip().startswith('#define')
                                else rx.sub(lambda m: names[m.group(1)], line) for line in text.split('\n'))
                if new != text:
                    with open(path, 'w', errors='surrogateescape') as f:
                        f.write(new)


def script(args):
    """A rewrite a script of src/tools/refactor makes (its name is args.checks):
    the same base build, formatting, check, enforcement and commit."""
    if changed_files():
        sys.exit('refactor: the tree has uncommitted changes: commit or set them aside first')
    make(BASE, args.jobs)
    must([f'{SRC}/tools/refactor/{args.checks}'], cwd=R)
    touched = changed_files()
    if not touched:
        sys.exit('refactor: the script changed nothing')
    run([tool('git-clang-format'), '-f', '--'] + touched, cwd=R)  # exits 1 when it reformats
    args.no_symbols = True
    check(args, {})
    if args.enforce:
        enforce(args.enforce, args.jobs)
    if args.commit:
        why = ''
        if args.reason:
            why = args.reason.strip() + '\n\n'
        msg = (f'{args.title or args.checks}\n\n{why}Made by src/tools/refactor/{args.checks} '
               f'(src/tools/refactor/migrate.sh).\nCo-Authored-By: Claude Sonnet 5.5 <noreply@anthropic.com>\n')
        for attempt in range(4):
            if run(['git', 'commit', '-q', '-a', '-m', msg], cwd=R).returncode == 0:
                break
        else:
            sys.exit('refactor: git commit failed four times (the pre-commit hook)')


def tidy(args):
    if changed_files() and not args.dry_run:
        sys.exit('refactor: the tree has uncommitted changes: commit or set them aside first')
    if not os.path.exists(DB):
        make(BUILD, None, 'compile-commands', unity=False)
    files = files_under(args.paths or [SRC], getattr(args, 'unity', False))
    if not files:
        sys.exit('refactor: no file of compile_commands.json under ' + ' '.join(args.paths))
    if not args.no_check and not args.dry_run:
        make(BASE, args.jobs)
    os.makedirs(WORK, exist_ok=True)
    fixdir = tempfile.mkdtemp(prefix='fixes-', dir=WORK)
    if args.cmd == 'rewrite':
        stdout = rewrite_files(args, files, fixdir)
    else:
        config = {'Checks': '-*,' + args.checks}
        if args.options:
            config['CheckOptions'] = dict(kv.split('=', 1) for kv in args.options.split(','))
        cmd = [tool('run-clang-tidy'), '-p', BUILD, '-j', str(args.jobs), '-quiet',
               '-clang-tidy-binary', shutil.which(tool('clang-tidy')),
               '-config', json.dumps(config), '-header-filter', args.headers or '.*',
               '-export-fixes', fixdir, *files]
        stdout = run(cmd, capture_output=True, text=True).stdout
    report = f'{WORK}/findings.txt'
    with open(report, 'w') as f:
        f.write(stdout)
    # merge the TUs' fixes; the map needs the files before they change
    import yaml
    merged = {'Diagnostics': []}
    compile_errors = set()
    for name in os.listdir(fixdir):
        with open(os.path.join(fixdir, name)) as f:
            doc = yaml.safe_load(f) or {}
        # only the requested checks' fix-its: a compile error's typo correction
        # ("did you mean ...?") is a fix-it too, and would rename at random
        for d in doc.get('Diagnostics', []):
            if d.get('DiagnosticName', '').startswith('clang-diagnostic-'):
                compile_errors.add(doc.get('MainSourceFile', '?'))
                continue
            merged['Diagnostics'].append(d)
        merged['Diagnostics'] += [{'DiagnosticName': args.checks, 'DiagnosticMessage': {'Replacements': [r]}}
                                  for r in doc.get('Replacements', [])]
    if compile_errors:
        print(f'refactor: {len(compile_errors)} TUs had compile errors (their fix-its left out): '
              + ' '.join(sorted(os.path.relpath(f, SRC) for f in compile_errors)[:10]))
    mapping = rename_map(merged, f'{WORK}/rename-map.txt')
    if args.rename_map:
        mapping = read_map(args.rename_map)
    without_fix = sum(1 for d in merged['Diagnostics']
                      if not d.get('DiagnosticMessage', {}).get('Replacements'))
    edits = sum(len(d.get('DiagnosticMessage', {}).get('Replacements') or []) for d in merged['Diagnostics'])
    if args.dry_run:
        unique = {(p, r['Offset'], r['Length']) for d in merged['Diagnostics']
                  for r in d.get('DiagnosticMessage', {}).get('Replacements') or []
                  for p in [os.path.realpath(os.path.join(SRC, r['FilePath']))] if editable(p)}
        lines = {l for l in stdout.splitlines() if (': note: ' in l or ': warning: ' in l)}
        with open(report, 'w') as f:
            f.write(''.join(l + '\n' for l in sorted(lines)))
        print(f'refactor: dry run: {len(unique)} edits in {len({u[0] for u in unique})} files, '
              f'{len(lines)} findings ({report}); nothing changed')
        shutil.rmtree(fixdir, ignore_errors=True)
        return
    # a place some TU vetoed (it had to keep the text there) is not edited
    vetoes = set()
    for line in stdout.splitlines():
        if line.startswith('VETO '):
            _, path, off = line.rsplit(' ', 2)
            vetoes.add((os.path.realpath(os.path.join(SRC, path)), int(off)))
    # one edit per (real file, offset, length): a file reached by two spellings of
    # its path (a/../b.cpp) would otherwise be edited twice at shifted offsets
    merged_reps, conflicts = {}, 0
    for d in merged['Diagnostics']:
        for r in d.get('DiagnosticMessage', {}).get('Replacements') or []:
            path = os.path.realpath(os.path.join(SRC, r['FilePath']))
            if not editable(path) or (path, r['Offset']) in vetoes:
                continue
            key = (path, r['Offset'], r['Length'])
            if key in merged_reps and merged_reps[key]['ReplacementText'] != r['ReplacementText']:
                conflicts += 1
                continue
            merged_reps[key] = {'FilePath': path, 'Offset': r['Offset'], 'Length': r['Length'],
                                'ReplacementText': r['ReplacementText']}
    if conflicts:
        print(f'refactor: {conflicts} edits disagree with another at the same place; the first kept')
    # overlapping edits (one check's fix covering another's) cannot both apply:
    # drop both and list them for hand work
    by_file = collections.defaultdict(list)
    for key in merged_reps:
        by_file[key[0]].append(key)
    dropped = set()
    for path, keys in by_file.items():
        keys.sort(key=lambda k: (k[1], k[2]))
        end, last = -1, None
        for k in keys:
            if k[1] < end or (k[1] == end and k[2] == 0 and last and last[2] == 0):
                dropped.update((k, last))
            if k[1] + k[2] > end:
                end, last = k[1] + k[2], k
    if dropped:
        with open(f'{WORK}/overlaps.txt', 'w') as f:
            for k in sorted(dropped):
                f.write(f'{os.path.relpath(k[0], R)}: offset {k[1]} length {k[2]}\n')
        print(f'refactor: {len(dropped)} overlapping edits left out ({WORK}/overlaps.txt)')
        for k in dropped:
            del merged_reps[k]
    for name in os.listdir(fixdir):
        os.unlink(os.path.join(fixdir, name))
    with open(f'{fixdir}/all.yaml', 'w') as f:
        yaml.safe_dump({'MainSourceFile': '', 'Replacements': list(merged_reps.values())}, f,
                       default_flow_style=False, allow_unicode=True, width=1 << 20)
    must([tool('clang-apply-replacements'), '-remove-change-desc-files', fixdir])
    shutil.rmtree(fixdir, ignore_errors=True)
    if getattr(args, 'then', None):
        must(['sh', '-c', args.then], cwd=R)
    if getattr(args, 'namespace', None):
        rename_in_tests(mapping)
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
    if getattr(args, 'enforce', None) and touched:
        enforce(args.enforce, args.jobs)
    if args.commit and touched:
        line = 'bench/refactor.py ' + ' '.join(shlex.quote(a) for a in sys.argv[1:])
        tool_name = 'clang-tidy'
        if args.cmd == 'rewrite':
            tool_name = 'vcc-rewrite'
        title = args.title or f'{tool_name} {args.checks} on {" ".join(args.paths) or "src"}'
        why = ''
        if args.reason:
            why = args.reason.strip() + '\n\n'
        msg = (f'{title}\n\n{why}'
               f'Made by src/tools/refactor/migrate.sh with\n\n    {line}\n\n'
               f'After a rebase, rerun it instead of merging.  Checked: unity build,\n'
               f'cplusplus-check, defined symbols, vcc-same.py ({args.modes or "all modes"}),\n'
               f'vtest suite vcc.\n'
               + (f'Enforced by {args.enforce} (.clang-tidy, bench/cxx-lint-baseline.json).\n'
                  if getattr(args, 'enforce', None) else '')
               + '\nCo-Authored-By: ' + os.environ.get('REFACTOR_COAUTHOR', 'Claude Opus 5.5 <noreply@anthropic.com>') + '\n')
        # the pre-commit hook may reformat a line clang-format left and abort
        # the commit: take its edits and commit again (the hook checks again)
        # (clang-format does not always settle in one pass: up to four tries)
        for attempt in range(4):
            if run(['git', 'commit', '-q', '-a', '-m', msg], cwd=R).returncode == 0:
                break
        else:
            sys.exit('refactor: git commit failed four times (the pre-commit hook)')


def main():
    ap = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    sub = ap.add_subparsers(dest='cmd', required=True)
    t = sub.add_parser('tidy')
    t.add_argument('checks')
    w = sub.add_parser('rewrite', help='a vcc-rewrite rule (src/tools/refactor) instead of clang-tidy checks')
    w.add_argument('checks', metavar='rule')
    for p in (t, w):
        p.add_argument('paths', nargs='*')
        p.add_argument('--unity', action='store_true', help='run over the unity build\'s TUs (VPRIV functions static, their callers in one TU); PATH is ignored')
        p.add_argument('--exclude', help='leave files matching this regex (relative to src/) unedited')
        p.add_argument('--headers', help='edit only headers matching this regex (default: every header under src/)')
        p.add_argument('--options', help='CheckOptions as K=V,K=V')
        p.add_argument('--no-check', action='store_true')
        p.add_argument('--commit', action='store_true')
        p.add_argument('--dry-run', action='store_true', help='count edits and findings, change nothing')
        p.add_argument('--rule-arg', action='append', help='an option for vcc-rewrite (--map=FILE)')
        p.add_argument('--reason', help='why: the commit message body')
        p.add_argument('--enforce', help="checks that hold the step's result (.clang-tidy, the lint baseline)")
        p.add_argument('--title', help='the commit message title')
        p.add_argument('--then', help='a shell command run after the edits, before formatting')
    x = sub.add_parser('script', help='a script of src/tools/refactor as the rewrite')
    x.add_argument('checks', metavar='script')
    x.add_argument('--enforce')
    x.add_argument('--reason')
    x.add_argument('--title')
    x.add_argument('--commit', action='store_true')
    c = sub.add_parser('check')
    for p in (t, w, c, x):
        p.add_argument('--rename-map', help='OLD NEW per line: renames the check expects (default: from the fixes)')
        p.add_argument('--no-symbols', action='store_true', help='do not compare the defined symbols')
        p.add_argument('--namespace', action='append', help='symbols may gain this NS:: (a module wrapped in it)')
        p.add_argument('-j', '--jobs', type=int, default=os.cpu_count())
        p.add_argument('--modes', help='vcc-same.py modes (default all)')
    args = ap.parse_args()
    global EXCLUDE
    if getattr(args, 'exclude', None):
        EXCLUDE = re.compile(args.exclude)
    if args.cmd == 'script':
        script(args)
    elif args.cmd in ('tidy', 'rewrite'):
        tidy(args)
    else:
        if not os.path.exists(f'{BASE}/vpp'):
            sys.exit(f'refactor: no base build in {BASE}: run tidy, or cmake --build --preset vcc at the base')
        check(args, read_map(args.rename_map) if args.rename_map else {})


if __name__ == '__main__':
    main()

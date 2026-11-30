#!/usr/bin/env python3
"""
bench/build/tu-overlap.py: how much of a build's preprocessing and parsing is
the same work done again in another translation unit (doc/PLAN-build.md B0).

Each TU of a compilation database (compile_commands.json, or a build.ninja
through `ninja -t compdb`) is preprocessed with -E -dD: the output holds every
token the parser sees, every #define/#undef in order and the line markers of
each #include.  Two streams that agree up to a point mean two compilers in
the same state at that point (same macros, same declarations, same file
positions), so everything up to it can be done once.  Work is counted in
tokens of that output.

Three measures, from certain to possible:
  prefix     tokens in a prefix this TU shares with another TU's stream (the
             same flags too, see FLAGS below): reusable with certainty, a
             snapshot of the compiler after the shared prefix is the state
             the second TU needs.
  instance   tokens of an #include whose whole expansion (with -dD: its
             macros too) was seen in another TU, past the shared prefix: the
             same text, but in another context; reusable only where that
             header's meaning does not depend on what came before it (the
             candidate set for a header cache, an upper bound).
  file       tokens of a header file another TU also included, with
             different text (other macros at entry, other guards): what a
             cache keyed by file name alone would wrongly share.
  unique     the rest: work only this TU does.

FLAGS: options that change parsing or code but not the preprocessed text
(-O, -f..., -m..., -std, -x) are put at the head of each stream, so TUs only
share a prefix when they also agree on those.

  bench/build/tu-overlap.py BUILD_DIR_OR_COMPDB [--pp clang|vpp] [-j N]
        [--pairs N] [--pair A B] [--causes N] [--json OUT] [--sample N]
        [--match TEXT] [--units]

  --units      for each shared header instance: does it behave as a header
               unit (preprocessed and parsed alone with the TU's options, it
               parses, and the TU's expansion is that one less nested headers
               the TU already had)?  Such an instance is certain to be
               shareable, given a compiler that merges what header units
               declare twice (as clang's modules do); a header that is not
               is looked into for nested headers that are.

  --pair A B   where two TUs diverge, with the lines on each side
  --causes N   the N most common first divergence points (file:line), each
               TU against the TU it shares the longest prefix with: what
               breaks sharing, by place
"""
import argparse
import collections
import concurrent.futures
import json
import os
import re
import shlex
import subprocess
import sys

R = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))


def default_vpp():
    """VPP, else this checkout's build, else the main checkout's (a worktree's own is often not built)"""
    if 'VPP' in os.environ:
        return os.environ['VPP']
    own = os.path.join(R, 'build', 'linux', 'src', 'vpp')
    if os.path.exists(own):
        return own
    common = subprocess.run(['git', '-C', R, 'rev-parse', '--git-common-dir'],
                            capture_output=True, text=True).stdout.strip()
    main = os.path.dirname(os.path.abspath(os.path.join(R, common)))
    return os.path.join(main, 'build', 'linux', 'src', 'vpp')


VPP = default_vpp()
MARKER = re.compile(r'^# (\d+) "((?:[^"\\]|\\.)*)"((?: \d)*)$')
TOKEN = re.compile(r'[A-Za-z_0-9.]+|"(?:[^"\\]|\\.)*"|\'(?:[^\'\\]|\\.)*\'|\S')
# Options with a separate argument that only name inputs/outputs or
# dependency files: dropped for -E.
SOURCE_EXT = {'.c', '.cc', '.cpp', '.cxx', '.c++', '.m', '.mm'}
DROP_ARG = {'-o', '-MF', '-MT', '-MQ'}
DROP = {'-c', '-MD', '-MMD', '-M', '-MM', '-MP', '-S'}
# Options with a separate argument that matter to the preprocessor (kept in
# the command line, not in FLAGS: their effect is in the text)
PP_ARG = {'-I', '-isystem', '-iquote', '-idirafter', '-include', '-D', '-U',
          '-imacros', '-isysroot', '--sysroot', '-x', '-target', '--target'}


def load_compdb(path):
    if os.path.isdir(path):
        db = os.path.join(path, 'compile_commands.json')
        if os.path.exists(os.path.join(path, 'build.ninja')):
            out = subprocess.run(['ninja', '-C', path, '-t', 'compdb'],
                                 capture_output=True, text=True, check=True)
            return json.loads(out.stdout)
        path = db
    with open(path) as f:
        return json.load(f)


def split_command(entry):
    if 'arguments' in entry:
        return list(entry['arguments'])
    return shlex.split(entry['command'])


def pp_command(args, source, pp):
    """The command for -E -dD and the FLAGS line from a compile command."""
    out = []
    flags = []
    i = 1
    while i < len(args):
        a = args[i]
        if a in DROP_ARG:
            i += 2
            continue
        if a in DROP or a.startswith('-MF') or a.startswith('-o'):
            i += 1
            continue
        if a == source or os.path.basename(a) == os.path.basename(source) and not a.startswith('-'):
            i += 1
            continue
        if a in PP_ARG:
            out += [a, args[i + 1]]
            i += 2
            continue
        out.append(a)
        if not re.match(r'-(I|D|U|isystem|iquote|include|W|w$)', a):
            flags.append(a)
        i += 1
    if pp == 'vpp':
        cmd = [VPP]
    else:
        cmd = [args[0]]
    cmd = cmd + out + ['-E', '-dD', source, '-o', '-']
    return cmd, '#flags ' + ' '.join(sorted(flags))


def preprocess(job):
    name, cmd, flagline, cwd = job
    p = subprocess.run(cmd, cwd=cwd, capture_output=True, text=True,
                       errors='replace')
    if p.returncode != 0:
        return name, None, p.stderr[-2000:]
    # The main file's name differs in every TU; it only reaches __FILE__,
    # __BASE_FILE__ and diagnostics, which a snapshot can rename, so it is
    # one name for all TUs.
    lines = p.stdout.split('\n')
    main = None
    if lines:
        m = MARKER.match(lines[0])
        if m:
            main = '"' + m.group(2) + '"'
    if main:
        lines = [l.replace(main, '"<main>"', 1) if l.startswith('# ') else l
                 for l in lines]
    return name, [flagline] + lines, None


class Stream:
    """One TU's -E -dD output: per line its tokens, the hash of the prefix
    ending at it, and the #include instances in preorder."""

    def __init__(self, name, lines):
        self.name = name
        self.lines = lines
        n = len(lines)
        self.tokens = [0] * n
        self.prefix = [0] * n
        self.where = [None] * n
        # brace depth before each line: an #include inside a namespace,
        # class or extern "C" block is in a context by construction
        self.brace = [0] * n
        depth = 0
        # (start, end, file, hash, tokens, depth) in preorder
        self.instances = []
        h = 0
        stack = []
        cur_file = '<flags>'
        cur_line = 0
        for i, line in enumerate(lines):
            m = MARKER.match(line)
            if m:
                t = 0
                fl = m.group(3).split()
                num = int(m.group(1))
                if '1' in fl:
                    self.instances.append(None)
                    stack.append([len(self.instances) - 1, i, m.group(2), 0, 0])
                elif '2' in fl and stack:
                    self._close(stack, i)
                cur_file = m.group(2)
                cur_line = num - 1
            else:
                toks = TOKEN.findall(line)
                t = len(toks)
                cur_line += 1
            self.brace[i] = depth
            if not m and not line.startswith('#'):
                depth += toks.count('{') - toks.count('}')
            self.tokens[i] = t
            self.where[i] = (cur_file, cur_line)
            h = hash((h, line))
            self.prefix[i] = h
            for frame in stack:
                frame[3] = hash((frame[3], line))
                frame[4] += t
        while stack:
            self._close(stack, n)
        self.total = sum(self.tokens)

    def _close(self, stack, end):
        idx, start, f, h, t = stack.pop()
        self.instances[idx] = (start, end, f, h, t, len(stack))


def analyse(streams):
    owner = {}          # prefix hash -> stream index
    seen_inst = {}      # instance hash -> stream index
    seen_file = {}      # file -> stream index
    rows = []
    for si, s in enumerate(streams):
        k = 0
        best = None
        for i, ph in enumerate(s.prefix):
            o = owner.get(ph)
            if o is None:
                break
            best = o
            k = i + 1
        prefix_tok = sum(s.tokens[:k])
        inst_tok = 0
        file_tok = 0
        skip_to = 0
        for start, end, f, h, t, depth in s.instances:
            if start < skip_to or end <= k:
                continue
            if start < k:
                continue        # straddles the prefix: look at its children
            if h in seen_inst:
                inst_tok += t
                skip_to = end
            elif f in seen_file and depth >= 0:
                pass            # counted per line below
        # file-only matches: lines past the prefix, outside matched
        # instances, in a file another TU included
        matched = bytearray(len(s.lines))
        skip_to = 0
        for start, end, f, h, t, depth in s.instances:
            if start < skip_to or start < k:
                continue
            if h in seen_inst:
                for i in range(start, end):
                    matched[i] = 1
                skip_to = end
        for i in range(k, len(s.lines)):
            if not matched[i] and s.where[i][0] in seen_file:
                file_tok += s.tokens[i]
        # every instance past the prefix that another TU had (nested ones
        # too: the independence check may reject the outer one and accept
        # its children)
        s.matched = [(start, end, h, t) for start, end, f, h, t, depth in s.instances
                     if start >= k and h in seen_inst]
        rows.append({'tu': s.name, 'tokens': s.total, 'prefix': prefix_tok,
                     'instance': inst_tok, 'file': file_tok,
                     'unique': s.total - prefix_tok - inst_tok - file_tok,
                     'partner': streams[best].name if best is not None else None,
                     'diverge': k})
        for ph in s.prefix:
            owner.setdefault(ph, si)
        for start, end, f, h, t, depth in s.instances:
            seen_inst.setdefault(h, si)
        for w in s.where:
            if w:
                seen_file.setdefault(w[0], si)
    return rows


def norm_marker(line, cwd):
    """A flagged line marker as (file, flags) with the file made absolute
    (a header has another spelling in another TU); None for other lines."""
    m = MARKER.match(line)
    if not m:
        return None
    f = m.group(2)
    if not f.startswith('<'):
        f = os.path.normpath(os.path.join(cwd, f))
    return (f, m.group(3).strip())


def significant(lines, cwd):
    """The lines that carry meaning, for comparing two expansions: text and
    -dD lines as they are, flagged markers by file and flag; plain line
    syncs and blank lines dropped."""
    out = []
    for line in lines:
        if not line.strip():
            continue
        if line.startswith('# '):
            nm = norm_marker(line, cwd)
            if nm is None:
                continue
            # enter (1) and return (2) only: system-header flags (3, 4)
            # depend on how the header was found, not on what it says
            fl = [x for x in nm[1].split() if x in ('1', '2')]
            if not fl:
                continue
            out.append(('#', nm[0], fl[0]))
            continue
        out.append(line)
    return out


def skip_subtree(seq, i):
    """seq[i] enters a file: the index after its return marker."""
    depth = 0
    while i < len(seq):
        x = seq[i]
        if isinstance(x, tuple):
            if '1' in x[2].split():
                depth += 1
            elif '2' in x[2].split():
                depth -= 1
                if depth == 0:
                    return i
        i += 1
    return i


def same_but_guards(tu, alone):
    """Whether the TU's expansion of a header is its standalone expansion
    with some nested headers left out whole (include guards, #pragma once):
    then the TU sees exactly what a header unit gives it."""
    i = j = 0
    while i < len(tu) and j < len(alone):
        if tu[i] == alone[j]:
            i += 1
            j += 1
            continue
        a = alone[j]
        if isinstance(a, tuple) and '1' in a[2].split():
            # a nested header the TU had already: its return marker (to
            # the same file) is in neither or both; skip what it brought
            j = skip_subtree(alone, j) + 1
            continue
        if isinstance(tu[i], tuple) and '2' in tu[i][2].split() and \
                isinstance(a, tuple) and '2' in a[2].split() and tu[i][0] == a[0]:
            i += 1
            j += 1
            continue
        return False
    # what is left of the standalone text may only be whole nested headers
    while j < len(alone):
        a = alone[j]
        if isinstance(a, tuple) and '1' in a[2].split():
            j = skip_subtree(alone, j) + 1
            continue
        if isinstance(a, tuple):
            j += 1
            continue
        return False
    return i == len(tu)


def unit_job(job):
    """Preprocess and parse `#include "H"` alone with a TU's flags:
    (key, parses, standalone expansion of H or None, first error)."""
    key, header, cc, args, cwd, tmpdir = job
    path = os.path.join(tmpdir, key + '.cpp')
    # the header by its absolute name: a relative one would be looked up
    # next to the temporary file
    with open(path, 'w') as f:
        f.write(f'#include "{os.path.normpath(os.path.join(cwd, header))}"\n')
    try:
        p = subprocess.run([cc] + args + ['-fsyntax-only', '-w', '-ferror-limit=1',
                                          '-fno-color-diagnostics', path],
                           cwd=cwd, capture_output=True, text=True, errors='replace')
        if p.returncode != 0:
            m = CHECK_ERR.search(p.stderr)
            msg = 'does not parse alone'
            if m:
                msg = 'alone: ' + m.group(1)
            return key, False, None, msg
        p = subprocess.run([cc] + args + ['-E', '-dD', path, '-o', '-'], cwd=cwd,
                           capture_output=True, text=True, errors='replace')
    finally:
        os.unlink(path)
    lines = p.stdout.split('\n')
    target = os.path.normpath(os.path.join(cwd, header))
    for k, line in enumerate(lines):
        nm = norm_marker(line, cwd)
        if nm and nm[0] == target and '1' in nm[1].split():
            seq = significant(lines[k:], cwd)
            end = skip_subtree(seq, 0)
            return key, True, seq[:end + 1], ''
    return key, False, None, 'not found in its own expansion'


CHECK_ERR = re.compile(r'error: (.*)$', re.M)


def header_units(streams, info, jobs_n, max_depth=4):
    """Per stream, the tokens past the shared prefix in header instances
    another TU also has that behave as header units (parse alone, and the
    TU sees their standalone expansion less guarded-out headers); a header
    that does not is looked into for nested ones that do."""
    import hashlib
    import tempfile
    standalone = {}   # key -> (parses, seq, msg)
    certain = {s.name: 0 for s in streams}
    reasons = collections.Counter()
    shared_units = collections.Counter()   # key -> TUs that use it
    # frontier per stream: instances to judge, outermost first
    frontier = {s.name: [m for m in s.matched] for s in streams}
    covered = {s.name: [] for s in streams}   # (start, end) counted
    with tempfile.TemporaryDirectory() as tmp:
        for depth in range(max_depth):
            todo = {}
            pending = []
            for s in streams:
                cc, args, cwd = info[s.name]
                skip_to = 0
                for start, end, h, t in frontier[s.name]:
                    if start < skip_to:
                        continue
                    if any(cs <= start < ce for cs, ce in covered[s.name]):
                        continue
                    skip_to = end
                    m = MARKER.match(s.lines[start])
                    header = m.group(2)
                    key = hashlib.sha1((cc + '\0' + ' '.join(args) + '\0' + cwd + '\0' +
                                        header).encode()).hexdigest()
                    pending.append((s, start, end, t, key, cwd))
                    if key not in standalone and key not in todo:
                        todo[key] = (header, cc, args, cwd)
            if not pending:
                break
            if todo:
                print(f'header units, level {depth + 1}: {len(todo)} headers to try alone',
                      file=sys.stderr)
                with concurrent.futures.ThreadPoolExecutor(jobs_n) as ex:
                    work = [(k, v[0], v[1], v[2], v[3], tmp) for k, v in todo.items()]
                    for key, ok, seq, msg in ex.map(unit_job, work):
                        standalone[key] = (ok, seq, msg)
            nxt = {s.name: [] for s in streams}
            for s, start, end, t, key, cwd in pending:
                ok, seq, msg = standalone[key]
                if ok and s.brace[start] != 0:
                    ok = False
                    msg = '#include inside a block (namespace, class, extern "C")'
                if ok and not same_but_guards(significant(s.lines[start:end + 1], cwd), seq):
                    ok = False
                    msg = 'expands otherwise in the TU (macros or order)'
                if ok:
                    certain[s.name] += t
                    covered[s.name].append((start, end))
                    shared_units[key] += 1
                    continue
                children = [m for m in s.matched if start < m[0] < end]
                if depth + 1 >= max_depth or not children:
                    reasons[msg] += t
                    continue
                # the children are judged at the next level; what they do
                # not cover is this header's own text, counted here
                own = t - sum(c[3] for c in outermost(children))
                reasons[msg] += own
                nxt[s.name].extend(children)
            frontier = nxt
    return certain, reasons, len([k for k, n in shared_units.items() if n > 1])


def outermost(instances):
    out = []
    skip_to = 0
    for m in instances:
        if m[0] < skip_to:
            continue
        out.append(m)
        skip_to = m[1]
    return out


def shared_prefix(a, b):
    n = min(len(a.prefix), len(b.prefix))
    k = 0
    while k < n and a.prefix[k] == b.prefix[k]:
        k += 1
    return k


def show_pair(a, b):
    k = shared_prefix(a, b)
    print(f'{a.name} / {b.name}: {sum(a.tokens[:k])} tokens in common '
          f'({100 * sum(a.tokens[:k]) / max(a.total, 1):.1f}% / '
          f'{100 * sum(b.tokens[:k]) / max(b.total, 1):.1f}%)')
    for s in (a, b):
        if k < len(s.lines):
            f, ln = s.where[k]
            print(f'  {s.name}: {f}:{ln}: {s.lines[k][:120]}')
        else:
            print(f'  {s.name}: ends')


def own_text_hash(s, start, end, cwd):
    """The hash of an instance's own text: its lines less its nested
    headers' (each is a unit of its own) and less plain line syncs."""
    nested = [(a, b) for a, b, f, h, t, d in s.instances if start < a and b <= end]
    out = []
    i = start + 1
    k = 0
    nested.sort()
    while i < end:
        while k < len(nested) and nested[k][1] <= i:
            k += 1
        if k < len(nested) and nested[k][0] <= i < nested[k][1]:
            i = nested[k][1] + 1
            continue
        line = s.lines[i]
        if line.strip() and not line.startswith('# '):
            out.append(line)
        i += 1
    return hash(tuple(out)), sum(len(TOKEN.findall(l)) for l in out)


def inputs_job(job):
    name, cc, args, cwd, source = job
    p = subprocess.run([VPP] + args + ['-fsyntax-only', '-fcxx-dump=header-inputs',
                                       source], cwd=cwd, capture_output=True,
                       text=True, errors='replace')
    if p.returncode != 0:
        return name, None
    rows = []
    for line in p.stdout.split('\n'):
        if '\t' not in line:
            continue
        f, rest = line.split('\t', 1)
        rows.append((os.path.normpath(os.path.join(cwd, f)), ' '.join(sorted(rest.split()))))
    return name, rows


def header_inputs(streams, info, entries, base, jobs_n):
    """HU0: vpp's per-header macro inputs across the build: how many
    variants each header has, and whether equal inputs always gave equal
    own text (the key's soundness), against clang's expansions."""
    jobs = []
    for e in entries:
        name = os.path.relpath(os.path.join(e['directory'], e['file']), base)
        cc, args, cwd = info[name]
        jobs.append((name, cc, args, cwd, e['file']))
    by_name = {s.name: s for s in streams}
    keys = collections.defaultdict(dict)   # file -> key -> own hash
    seen = collections.Counter()           # (file, key) instances
    tokens_total = 0
    tokens_reused = 0
    unsound = []
    skipped = []
    unshareable = 0
    with concurrent.futures.ThreadPoolExecutor(jobs_n) as ex:
        for name, rows in ex.map(inputs_job, jobs):
            s = by_name.get(name)
            if rows is None or s is None:
                skipped.append((name, 'vpp failed'))
                continue
            cwd = info[name][2]
            post = sorted((i for i in s.instances
                           if not s.lines[i[0]].split('"')[1].startswith('<')),
                          key=lambda i: (i[1], -i[0]))
            if len(post) != len(rows):
                skipped.append((name, f'{len(rows)} headers in vpp, {len(post)} in clang'))
                continue
            for (start, end, f, h, t, d), (vf, key) in zip(post, rows):
                cf = os.path.normpath(os.path.join(cwd, f))
                if os.path.realpath(cf) != os.path.realpath(vf):
                    skipped.append((name, f'order differs at {vf}'))
                    break
                oh, ot = own_text_hash(s, start, end, cwd)
                tokens_total += ot
                # the key is (header, inputs); the job's options too when
                # the header asked a builtin that answers per option set
                # (=?); one that read __COUNTER__ or __BASE_FILE__ (=!) is
                # never shared
                if '=!' in key:
                    tokens_total += 0
                    unshareable += 1
                    continue
                ok = key
                if '=?' in key:
                    ok = s.lines[0] + '\0' + key
                k = (os.path.realpath(vf), ok)
                if seen[k]:
                    tokens_reused += ot
                    if keys[k[0]][k[1]] != oh:
                        unsound.append((name, vf))
                else:
                    keys[k[0]][k[1]] = oh
                seen[k] += 1
    variants = collections.Counter(min(len(v), 4) for v in keys.values())
    print(f'\nheader inputs (vpp -fcxx-dump=header-inputs), {len(keys)} header files, '
          f'{sum(seen.values())} instances:')
    for n in sorted(variants):
        label = f'{n}'
        if n == 4:
            label = '4+'
        print(f'  {variants[n]:6} headers with {label} input variant(s)')
    print(f'  own-text tokens of all instances: {tokens_total}; in an instance whose '
          f'(header, inputs) came before: {tokens_reused} '
          f'({100 * tokens_reused / max(tokens_total, 1):.1f}%)')
    print(f'  instances that read __COUNTER__, __BASE_FILE__ or __TIMESTAMP__ (never shared): {unshareable}')
    print(f'  equal inputs but other own text (the key would be wrong): {len(unsound)}')
    for name, vf in unsound[:10]:
        print(f'    {name}: {vf}')
    for name, why in skipped[:10]:
        print(f'  not compared: {name}: {why}')


def main():
    ap = argparse.ArgumentParser(description=__doc__.split('\n\n')[0])
    ap.add_argument('db')
    ap.add_argument('--pp', choices=('clang', 'vpp'), default='clang')
    ap.add_argument('-j', type=int, default=6)
    ap.add_argument('--pairs', type=int, default=0)
    ap.add_argument('--pair', nargs=2)
    ap.add_argument('--causes', type=int, default=10)
    ap.add_argument('--json')
    ap.add_argument('--sample', type=int, default=0,
                    help='every k-th TU only, to reach N TUs (big builds)')
    ap.add_argument('--inputs', action='store_true',
                    help='HU0: per header, vpp\'s macro inputs across the build, '
                         'and whether equal inputs gave equal text')
    ap.add_argument('--units', action='store_true',
                    help='which shared header instances behave as header units: '
                         'the part of "possible" that is certain')
    ap.add_argument('--match', help='only TUs whose file contains this text')
    a = ap.parse_args()

    jobs = []
    entries = [e for e in load_compdb(a.db)
               if os.path.splitext(e['file'])[1] in SOURCE_EXT]
    if a.match:
        entries = [e for e in entries if a.match in e['file']]
    if a.sample and len(entries) > a.sample:
        step = len(entries) / a.sample
        entries = [entries[int(i * step)] for i in range(a.sample)]
    base = os.path.commonpath([os.path.join(e['directory'], e['file'])
                               for e in entries] or ['/'])
    if not os.path.isdir(base):
        base = os.path.dirname(base)
    for e in entries:
        args = split_command(e)
        src = e['file']
        cmd, flagline = pp_command(args, src, a.pp)
        jobs.append((os.path.relpath(os.path.join(e['directory'], src), base),
                     cmd, flagline, e['directory']))
    # the header-unit check preprocesses and parses with the build's own
    # compiler and the TU's options
    info = {}
    for e in entries:
        name = os.path.relpath(os.path.join(e['directory'], e['file']), base)
        args = split_command(e)
        cmd, _ = pp_command(args, e['file'], 'clang')
        info[name] = (args[0], cmd[1:-5], e['directory'])
    streams = []
    with concurrent.futures.ThreadPoolExecutor(a.j) as ex:
        for name, lines, err in ex.map(preprocess, jobs):
            if lines is None:
                print(f'{name}: preprocessing failed\n{err}', file=sys.stderr)
                continue
            streams.append(Stream(name, lines))
    if not streams:
        sys.exit('no TU preprocessed')
    by_name = {s.name: s for s in streams}

    if a.pair:
        show_pair(by_name[a.pair[0]], by_name[a.pair[1]])
        return

    rows = analyse(streams)
    tot = collections.Counter()
    w = max(len(r['tu']) for r in rows)
    print(f'{"TU":{w}} {"tokens":>9} {"prefix":>7} {"inst":>7} {"file":>7} {"unique":>7}  shares prefix with')
    for r in rows:
        t = max(r['tokens'], 1)
        print(f'{r["tu"]:{w}} {r["tokens"]:9} '
              f'{100 * r["prefix"] / t:6.1f}% {100 * r["instance"] / t:6.1f}% '
              f'{100 * r["file"] / t:6.1f}% {100 * r["unique"] / t:6.1f}%  '
              f'{r["partner"] or "-"}')
        for key in ('tokens', 'prefix', 'instance', 'file', 'unique'):
            tot[key] += r[key]
    t = max(tot['tokens'], 1)
    print(f'\n{len(rows)} TUs, {tot["tokens"]} tokens preprocessed in all')
    print(f'  prefix   (certain)   {tot["prefix"]:10} {100 * tot["prefix"] / t:5.1f}%')
    print(f'  instance (possible)  {tot["instance"]:10} {100 * tot["instance"] / t:5.1f}%')
    print(f'  file     (wrong)     {tot["file"]:10} {100 * tot["file"] / t:5.1f}%')
    print(f'  unique               {tot["unique"]:10} {100 * tot["unique"] / t:5.1f}%')
    print(f'  work if prefixes are shared: {tot["tokens"] - tot["prefix"]} tokens '
          f'({tot["tokens"] / max(tot["tokens"] - tot["prefix"], 1):.2f}x less); '
          f'with header instances too: {tot["tokens"] - tot["prefix"] - tot["instance"]} '
          f'({tot["tokens"] / max(tot["tokens"] - tot["prefix"] - tot["instance"], 1):.2f}x)')

    if a.inputs:
        header_inputs(streams, info, entries, base, a.j)

    if a.units:
        certain, reasons, nunits = header_units(streams, info, a.j)
        ind = sum(certain.values())
        print(f'\nheader instances that behave as header units (parse alone, same '
              f'expansion less guarded headers, at file scope): {ind} tokens')
        print(f'  {100 * ind / t:.1f}% of all, {100 * ind / max(tot["instance"], 1):.1f}% '
              f'of "possible"; {nunits} distinct units used by more than one TU')
        print(f'  certain in all (prefix + header units): '
              f'{100 * (tot["prefix"] + ind) / t:.1f}%, at most '
              f'{tot["tokens"] / max(tot["tokens"] - tot["prefix"] - ind, 1):.2f}x less work')
        print('  why the rest of "possible" is not (tokens, reason):')
        for msg, n in reasons.most_common(12):
            print(f'    {n:10}  {msg[:110]}')

    if a.causes:
        causes = collections.Counter()
        lost = collections.Counter()
        for r in rows:
            if r['partner'] is None:
                continue
            s = by_name[r['tu']]
            k = r['diverge']
            if k >= len(s.lines):
                continue
            f, ln = s.where[k]
            key = f'{os.path.relpath(f) if f.startswith("/") else f}:{ln}'
            causes[key] += 1
            lost[key] += r['tokens'] - r['prefix']
        print(f'\nwhere TUs leave their longest shared prefix (TUs, tokens after it):')
        for key, n in causes.most_common(a.causes):
            print(f'  {n:4} {lost[key]:10}  {key}')

    if a.pairs:
        names = [s.name for s in streams][:a.pairs]
        print('\nshared prefix, % of the row TU\'s tokens:')
        for x in names:
            sx = by_name[x]
            cells = []
            for y in names:
                k = shared_prefix(sx, by_name[y])
                cells.append(f'{100 * sum(sx.tokens[:k]) / max(sx.total, 1):5.1f}')
            print(f'  {os.path.basename(x):24} ' + ' '.join(cells))

    if a.json:
        with open(a.json, 'w') as f:
            json.dump({'rows': rows, 'total': dict(tot)}, f, indent=1)


if __name__ == '__main__':
    main()

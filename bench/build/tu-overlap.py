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
        [--match TEXT]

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
                t = len(TOKEN.findall(line))
                cur_line += 1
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

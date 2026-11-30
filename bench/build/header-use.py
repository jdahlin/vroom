#!/usr/bin/env python3
"""
bench/build/header-use.py: how much of the headers a build's TUs include
they use (doc/PLAN-header-units.md, "30x needs laziness").

Inputs: per TU K, vpp's -fcxx-dump=analysis (top-level declarations with
their first and last positions) in AN/K.out and -fcxx-dump=lookup-claims
(each name lookup: where, and the declaration it found) in LC/K.out, as
`vpp --batch` with VPP_BATCH_OUT writes them, and the batch's JOBS file
(the main file is a job's last argument).

A header declaration is used by a TU when the TU's own text looks it up, or
a used declaration does (the closure over recorded lookups).  Rough in both
directions: a namespace block is one top-level declaration, used whole when
one thing in it is (lines over-count); only recorded lookups are followed,
not members through `.`/`->`, bases, layouts, end-of-TU instantiations
(under-count).

  bench/build/header-use.py JOBS AN LC [-v]

Prints per TU (with -v) and in all: header declarations and lines included,
used; and over the build: distinct header declarations, the ones any TU
uses, and the lines a build processes today (every TU its headers) against
the lines used once per build.
"""
import bisect
import collections
import os
import re
import sys

POS = re.compile(r'(.*):(\d+):(\d+)$')


def read_declarations(path):
    out = []
    for line in open(path, errors='replace'):
        p = line.split()
        if len(p) < 3:
            continue
        a, b = POS.match(p[1]), POS.match(p[2])
        if not a or not b or a.group(1) != b.group(1):
            continue
        out.append((os.path.normpath(a.group(1)),
                    (int(a.group(2)), int(a.group(3))),
                    (int(b.group(2)), int(b.group(3)))))
    return out


class Index:
    def __init__(self, decls):
        self.by_file = collections.defaultdict(list)
        for k, (f, a, b) in enumerate(decls):
            self.by_file[f].append((a, b, k))
        for f in self.by_file:
            self.by_file[f].sort()

    def find(self, f, at):
        lst = self.by_file.get(os.path.normpath(f))
        if not lst:
            return None
        i = bisect.bisect_right(lst, (at, (1 << 30, 0), 1 << 30)) - 1
        while i >= 0:
            a, b, k = lst[i]
            if a <= at <= b:
                return k
            if b < at:
                return None
            i -= 1
        return None


def main():
    verbose = '-v' in sys.argv
    args = [a for a in sys.argv[1:] if a != '-v']
    jobs, an_dir, lc_dir = args
    mains = [line.rstrip('\n').split('\x1f')[-1] for line in open(jobs)]
    build_decls = {}          # (file, start) -> lines
    build_used = set()
    included_lines = used_lines = 0
    tu_count = 0
    for k, main_file in enumerate(mains):
        an = os.path.join(an_dir, f'{k}.out')
        lc = os.path.join(lc_dir, f'{k}.out')
        if not os.path.exists(an) or not os.path.exists(lc):
            continue
        decls = read_declarations(an)
        if not decls:
            continue
        tu_count += 1
        index = Index(decls)
        main_name = os.path.basename(main_file)
        in_main = {i for i, (f, a, b) in enumerate(decls)
                   if os.path.basename(f) == main_name}
        edges = collections.defaultdict(set)
        roots = set()
        for line in open(lc, errors='replace'):
            p = line.rstrip('\n').split('\t')
            if len(p) < 5:
                continue
            try:
                ln, col = map(int, p[1].split(':'))
            except ValueError:
                continue
            m = POS.match(p[4])
            if not m:
                continue
            target = index.find(m.group(1), (int(m.group(2)), int(m.group(3))))
            if target is None:
                continue
            source = index.find(p[0], (ln, col))
            if os.path.basename(p[0]) == main_name or source in in_main:
                roots.add(target)
            elif source is not None:
                edges[source].add(target)
        seen = set(roots) | in_main
        stack = list(seen)
        while stack:
            i = stack.pop()
            for t in edges[i]:
                if t not in seen:
                    seen.add(t)
                    stack.append(t)
        header = [i for i in range(len(decls)) if i not in in_main]
        used = [i for i in header if i in seen]

        def lines(ks):
            return sum(decls[i][2][0] - decls[i][1][0] + 1 for i in ks)
        hl, ul = lines(header), lines(used)
        included_lines += hl
        used_lines += ul
        for i in header:
            f, a, b = decls[i]
            build_decls[(f, a)] = b[0] - a[0] + 1
        for i in used:
            f, a, b = decls[i]
            build_used.add((f, a))
        if verbose:
            print(f'{main_name:40} header declarations {len(used):5} of {len(header):6} used; '
                  f'lines {ul:7} of {hl:7} ({100 * ul / max(hl, 1):.1f}%)')
    distinct_lines = sum(build_decls.values())
    union_lines = sum(build_decls[k] for k in build_used)
    print(f'{tu_count} TUs')
    print(f'  per TU, summed: header lines included {included_lines}, used {used_lines} '
          f'({100 * used_lines / max(included_lines, 1):.1f}%)')
    print(f'  over the build: distinct header declarations {len(build_decls)}, used by any TU '
          f'{len(build_used)} ({100 * len(build_used) / max(len(build_decls), 1):.1f}%)')
    print(f'    distinct header lines {distinct_lines}, used by any TU {union_lines} '
          f'({100 * union_lines / max(distinct_lines, 1):.1f}%)')
    print(f'  header lines processed today (every TU its headers): {included_lines}')
    print(f'    once per build, all of them (sharing): {distinct_lines} '
          f'({included_lines / max(distinct_lines, 1):.1f}x less)')
    print(f'    once per build, only what is used (sharing + laziness): {union_lines} '
          f'({included_lines / max(union_lines, 1):.1f}x less)')


if __name__ == '__main__':
    main()

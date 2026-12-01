#!/usr/bin/env python3
"""
bench/v8/roots.py: the root failures of V8's TUs, ranked by how many TUs
contain each (doc/AUDIT-v8.md).

A TU's first error is often not its cause: a declaration the parser keeps as
tokens is reported only when nothing else failed, and every later use of it
fails.  This asks the front end itself, `-fsyntax-only
-fcxx-dump=unsupported,analysis`: each declaration kept as tokens, and each
construct without rules that is not held up by another failure (no held=),
is a root.  The TUs and their command lines are bench/v8/run.py's (the same
build in work/v8-root/v8/out/clang); every C++ TU is analysed.

  bench/v8/roots.py [-j N] [--timeout S] [--top N] [--force] [PAT]

Each root is printed with the number of TUs that have it, the number whose
only root it is, and an example place.  Results are cached in
build/v8/roots.json (key: command line, source and vpp size and mtime).
"""
import argparse
import concurrent.futures
import importlib.util
import json
import os
import re
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
R = os.path.dirname(os.path.dirname(HERE))

spec = importlib.util.spec_from_file_location(
    'v8_run', os.path.join(HERE, 'run.py'))
v8 = importlib.util.module_from_spec(spec)
spec.loader.exec_module(v8)

CACHE = os.path.join(v8.OUT, 'roots.json')


def place(text):
    return re.sub(r'^(\.\./)+', '', os.path.normpath(text))


def roots_of(vpp, src, args, timeout):
    """{root: example place}, or None on a timeout"""
    cmd = (['nice', '-n', '15', vpp] + args +
           ['-fsyntax-only', '-fcxx-dump=unsupported,analysis', src])
    try:
        p = subprocess.run(cmd, cwd=v8.BUILD, capture_output=True, text=True,
                           errors='replace', timeout=timeout)
    except subprocess.TimeoutExpired:
        return None
    roots = {}
    for line in p.stdout.splitlines():
        if line.endswith(' not-parsed'):
            parts = line.split(' ')
            if len(parts) >= 4:
                where = place(parts[1])
                roots.setdefault('not parsed: ' + where, where)
            continue
        if not line.startswith('[') or '\theld=' in line:
            continue
        fields = line.split('\t')
        head = fields[0].split(' ')
        detail = ''
        if len(fields) > 1:
            detail = re.sub(r"'[^']*'", "'_'",
                            re.sub(r'/\S*/src/', '', fields[1]))[:120]
        site = ''
        if len(fields) > 2:
            site = re.sub(r'.*/src/', '', fields[2])
        key = '%s %s %s: %s' % (head[0], ' '.join(head[1:-1]), site, detail)
        roots.setdefault(key, place(head[-1]))
    return roots


def key_of(vpp, src, args):
    s = os.stat(os.path.join(v8.BUILD, src))
    v = os.stat(vpp)
    return json.dumps([src, s.st_size, int(s.st_mtime), v.st_size,
                       int(v.st_mtime), args])


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('pattern', nargs='?', default='')
    ap.add_argument('-j', type=int, default=8)
    ap.add_argument('--timeout', type=int, default=300)
    ap.add_argument('--top', type=int, default=60)
    ap.add_argument('--force', action='store_true')
    ap.add_argument('--bin-dir', default=os.path.join(R, 'build/linux/src'))
    a = ap.parse_args()
    vpp = os.path.join(a.bin_dir, 'vpp')
    os.makedirs(v8.OUT, exist_ok=True)
    cache = {}
    if os.path.exists(CACHE) and not a.force:
        cache = json.load(open(CACHE))
    tus = [(src, args) for src, cxx, args in v8.commands()
           if cxx and re.search(a.pattern, src)]
    keys = {src: key_of(vpp, src, args) for src, args in tus}
    todo = [(src, args) for src, args in tus if keys[src] not in cache]
    if todo:
        print('analysing %d of %d TUs (-j %d)' % (len(todo), len(tus), a.j),
              flush=True)
    with concurrent.futures.ThreadPoolExecutor(a.j) as ex:
        futs = {ex.submit(roots_of, vpp, src, args, a.timeout): src
                for src, args in todo}
        for n, f in enumerate(concurrent.futures.as_completed(futs)):
            roots = f.result()
            if roots is not None:
                cache[keys[futs[f]]] = roots
            if n % 100 == 99:
                json.dump(cache, open(CACHE, 'w'))
    json.dump(cache, open(CACHE, 'w'))
    count = {}
    alone = {}
    example = {}
    clean = 0
    for src, _ in tus:
        roots = cache.get(keys[src])
        if roots is None:
            continue
        if not roots:
            clean += 1
        for g, where in roots.items():
            count[g] = count.get(g, 0) + 1
            example.setdefault(g, where)
        if len(roots) == 1:
            g = list(roots)[0]
            alone[g] = alone.get(g, 0) + 1
    print('%d C++ TUs, %d without a root' % (len(tus), clean))
    print('root failures (TUs with it, TUs with only it):')
    for g, n in sorted(count.items(), key=lambda x: -x[1])[:a.top]:
        where = ''
        if not g.startswith('not parsed'):
            where = '  e.g. ' + example[g]
        print('%5d %4d  %s%s' % (n, alone.get(g, 0), g[:160], where))
    return 0


if __name__ == '__main__':
    sys.exit(main())

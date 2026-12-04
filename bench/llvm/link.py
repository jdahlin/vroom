#!/usr/bin/env python3
"""
bench/llvm/link.py: llc and opt linked from vcc's objects where vpp compiles
the TU and the clang build's elsewhere (bench/llvm/run.py describes that
build), then run on LLVM's own tests against the clang build's binaries.

In build/llvm-link/tree it lays out the clang build's object paths (a link to
clang's object, or vcc's), remakes the static libraries with the clang build's
archiver and links each program with the clang build's command.
work/llvm-build is only read.

  bench/llvm/link.py [-j N] [--timeout S] [--force] [--no-compile]
                     [--reuse] [--linker vlink] [--tree DIR] [--tests STEP]
                     [--only PAT]... [--skip PAT]... [--list FILE]
                     [PROGRAM]...

PROGRAM is a ninja target of the clang build (default bin/llc bin/opt).
vcc's objects are in build/llvm-link/vcc at the build's object paths.  An
object that bench/llvm/run.py built (build/llvm, named after the source) for
the same command line, source and vpp is taken from there instead of compiled
again (--reuse: built by any vpp); a source the build compiles twice is
always compiled here.
--no-compile takes the objects of an earlier run as they are.  --only and
--skip (regular expressions on the object's path) and --list (a file of
object paths) choose the vcc objects, for bisection.
--tests STEP runs every STEPth .ll file of test/CodeGen/{AArch64,X86} through
llc -O2 and of test/Transforms through opt -O2 -S, with both builds; where
the clang build's binary succeeds, vcc's must print the same.
"""
import argparse
import concurrent.futures
import importlib.util
import json
import os
import re
import shlex
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
spec = importlib.util.spec_from_file_location(
    'llvm_run', os.path.join(HERE, 'run.py'))
run = importlib.util.module_from_spec(spec)
spec.loader.exec_module(run)

WORK = run.WORK
BUILD = run.BUILD
SOURCE = os.path.join(WORK, 'llvm-project', 'llvm')
OUT = os.path.join(ROOT, 'build', 'llvm-link')
OBJECTS = os.path.join(OUT, 'vcc')
TREE = os.path.join(OUT, 'tree')
CACHE = os.path.join(OUT, 'cache.json')


def ninja(*args):
    return subprocess.run(['ninja', '-C', BUILD] + list(args), check=True,
                          capture_output=True, text=True).stdout


def inputs(target):
    """The explicit inputs of a ninja target."""
    out = []
    for line in ninja('-t', 'query', target).splitlines():
        if line.startswith('  outputs:'):
            break
        word = line.strip()
        if line.startswith('    ') and not word.startswith('|'):
            out.append(word)
    return out


def build_step(text, target, tool):
    """The `tool` command of the ninja step that writes `target`."""
    for line in text.splitlines():
        if ' -o %s ' % target not in line + ' ' and \
                ' %s ' % target not in line:
            continue
        for part in line.split('&&'):
            words = shlex.split(part)
            if words and tool(words) and target in words:
                return words
    sys.exit('no command for %s' % target)


def is_link(words):
    return os.path.basename(words[0]).startswith('clang') and '-o' in words


def is_ar(words):
    return 'llvm-ar' in os.path.basename(words[0])


def compile_one(vpp, target, source, args, timeout):
    path = os.path.join(OBJECTS, target)
    os.makedirs(os.path.dirname(path), exist_ok=True)
    if os.path.exists(path):
        os.remove(path)
    command = ['nice', '-n', '15', vpp] + args + ['-c', source, '-o', path]
    try:
        p = subprocess.run(command, cwd=BUILD, capture_output=True,
                           timeout=timeout)
    except subprocess.TimeoutExpired:
        return False
    return p.returncode == 0


def run_object(source):
    """bench/llvm/run.py's object for `source`, if its cache says it is
    current."""
    path = os.path.join(run.OUT, os.path.relpath(source, WORK).replace(
        '/', '_') + '.o')
    return path


def same(old, new, reuse):
    """Whether an object built under key `old` serves for `new`: the same
    command line and source, and the same vpp unless `reuse`."""
    if reuse:
        return old[:3] == new[:3]
    return old == new


def compile_all(a, commands, targets):
    """The targets that vpp compiles."""
    cache = {}
    if os.path.exists(CACHE):
        with open(CACHE) as f:
            cache = json.load(f)
    if a.no_compile:
        return {t for t in targets if cache.get(t, {}).get('ok')}
    vpp = os.path.abspath(os.path.join(a.bin_dir, 'vpp'))
    stamp = os.stat(vpp)
    run_cache = {}
    if os.path.exists(run.CACHE):
        with open(run.CACHE) as f:
            run_cache = json.load(f)
    twice = set()
    seen = set()
    for source, _ in commands.values():
        if source in seen:
            twice.add(source)
        seen.add(source)
    todo = []
    ok = set()
    imported = 0
    for target in targets:
        source, args = commands[target]
        s = os.stat(os.path.join(BUILD, source))
        key = [args, s.st_size, s.st_mtime, stamp.st_size, stamp.st_mtime]
        old = cache.get(target)
        if not a.force and old is not None and \
                same(old['key'], key, a.reuse):
            if old['ok']:
                ok.add(target)
            continue
        # run.py's object, built from the same command line by this vpp
        theirs = run_cache.get(source)
        path = run_object(source)
        if not a.force and source not in twice and theirs is not None and \
                same(json.loads(theirs['key']), key, a.reuse) and \
                theirs['result']['state'] == 'ok' and os.path.exists(path):
            mine = os.path.join(OBJECTS, target)
            os.makedirs(os.path.dirname(mine), exist_ok=True)
            if os.path.lexists(mine):
                os.remove(mine)
            os.link(path, mine)
            cache[target] = {'key': key, 'ok': True}
            ok.add(target)
            imported += 1
            continue
        todo.append((target, source, args, key))
    print('%d objects from bench/llvm/run.py, %d to compile' %
          (imported, len(todo)), file=sys.stderr)

    def save():
        with open(CACHE, 'w') as f:
            json.dump(cache, f)

    with concurrent.futures.ThreadPoolExecutor(a.j) as pool:
        futures = {}
        for target, source, args, key in todo:
            future = pool.submit(compile_one, vpp, target, source, args,
                                 a.timeout)
            futures[future] = (target, key)
        done = concurrent.futures.as_completed(futures)
        for n, future in enumerate(done, 1):
            target, key = futures[future]
            cache[target] = {'key': key, 'ok': future.result()}
            if future.result():
                ok.add(target)
            else:
                print('vpp failed: %s' % target, file=sys.stderr)
            if n % 50 == 0:
                save()
                print('compiled %d/%d' % (n, len(todo)), file=sys.stderr)
    save()
    return ok


def place(source, path):
    """Make `path` a link to `source`."""
    os.makedirs(os.path.dirname(path), exist_ok=True)
    if os.path.lexists(path):
        os.remove(path)
    os.symlink(source, path)


def choose(a, ok):
    chosen = set(ok)
    if a.list:
        with open(a.list) as f:
            chosen &= set(f.read().split())
    if a.only:
        chosen = {t for t in chosen if any(re.search(p, t) for p in a.only)}
    for pattern in a.skip:
        chosen = {t for t in chosen if not re.search(pattern, t)}
    return chosen


def link(a, text, program, archives, chosen):
    for target in inputs(program):
        if target.endswith('.a'):
            continue
        source = os.path.join(BUILD, target)
        if target in chosen:
            source = os.path.join(OBJECTS, target)
        place(source, os.path.join(TREE, target))
    command = build_step(text, program, is_link)
    if a.linker == 'vlink':
        vlink = os.path.abspath(os.path.join(a.bin_dir, 'vlink'))
        command = command + ['--ld-path=' + vlink]
    os.makedirs(os.path.join(TREE, os.path.dirname(program)), exist_ok=True)
    p = subprocess.run(command, cwd=TREE, capture_output=True, text=True,
                       errors='replace')
    if p.returncode != 0:
        print(p.stderr[-20000:])
        sys.exit('%s: link failed' % program)
    print('%s linked (%s)' % (program, a.linker))


def make_archives(text, archives, chosen):
    for archive, members in sorted(archives.items()):
        for member in members:
            source = os.path.join(BUILD, member)
            if member in chosen:
                source = os.path.join(OBJECTS, member)
            place(source, os.path.join(TREE, member))
        path = os.path.join(TREE, archive)
        os.makedirs(os.path.dirname(path), exist_ok=True)
        if os.path.exists(path):
            os.remove(path)
        command = build_step(text, archive, is_ar)
        subprocess.run(command, cwd=TREE, check=True)


def test_files(step):
    out = []
    for tool, directories in (
            ('llc', ('test/CodeGen/AArch64', 'test/CodeGen/X86')),
            ('opt', ('test/Transforms',))):
        files = []
        for directory in directories:
            for dirpath, _, names in os.walk(os.path.join(SOURCE, directory)):
                files += [os.path.join(dirpath, n) for n in names
                          if n.endswith('.ll')]
        out += [(tool, f) for f in sorted(files)[::step]]
    return out


def run_tests(a, programs):
    tools = {os.path.basename(p) for p in programs}
    tests = [t for t in test_files(a.tests) if t[0] in tools]

    def one(test):
        tool, path = test
        args = {'llc': ['-O2', '-o', '-'], 'opt': ['-O2', '-S']}[tool]
        results = []
        for build in (BUILD, TREE):
            try:
                p = subprocess.run([os.path.join(build, 'bin', tool)] +
                                   args + [path], capture_output=True,
                                   timeout=120)
                results.append((p.returncode, p.stdout))
            except subprocess.TimeoutExpired:
                results.append((None, b'timeout'))
        return test, results

    counts = {'same': 0, 'skipped': 0}
    failed = []
    with concurrent.futures.ThreadPoolExecutor(a.j) as pool:
        for (tool, path), (theirs, ours) in pool.map(one, tests):
            if theirs[0] != 0:
                counts['skipped'] += 1
            elif theirs == ours:
                counts['same'] += 1
            else:
                failed.append((tool, os.path.relpath(path, SOURCE), ours[0]))
    for tool, path, status in failed:
        print('DIFFERS %s %s (exit %s)' % (tool, path, status))
    print('tests: %d the same, %d differ, %d skipped (clang\'s fails)' %
          (counts['same'], len(failed), counts['skipped']))
    return not failed


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('programs', nargs='*', default=['bin/llc', 'bin/opt'])
    ap.add_argument('-j', type=int, default=8)
    ap.add_argument('--timeout', type=int, default=300)
    ap.add_argument('--force', action='store_true')
    ap.add_argument('--no-compile', action='store_true')
    ap.add_argument('--reuse', action='store_true',
                    help='objects of an older vpp serve too')
    ap.add_argument('--linker', choices=('lld', 'vlink'), default='lld')
    ap.add_argument('--tests', type=int, default=0, metavar='STEP')
    ap.add_argument('--only', action='append', default=[])
    ap.add_argument('--skip', action='append', default=[])
    ap.add_argument('--list')
    ap.add_argument('--tree')
    ap.add_argument('--bin-dir', default=os.path.join(ROOT, 'build/linux/src'))
    a = ap.parse_args()
    global TREE
    if a.tree:
        TREE = os.path.abspath(a.tree)
    os.makedirs(OUT, exist_ok=True)

    commands = {}
    for source, _, args, output in run.commands():
        commands[os.path.relpath(output, BUILD)] = (source, args)
    text = ninja('-t', 'commands', *a.programs)
    needed = set()
    archives = {}
    for program in a.programs:
        # the libraries a library needs are on the link line, not inputs
        words = inputs(program) + build_step(text, program, is_link)
        for target in words:
            if target.endswith('.a'):
                if target not in archives:
                    archives[target] = inputs(target)
                    needed.update(archives[target])
            elif target.endswith('.o') and target in inputs(program):
                needed.add(target)
    missing = sorted(t for t in needed if t not in commands)
    if missing:
        sys.exit('no compile command for %s' % missing[0])
    ok = compile_all(a, commands, sorted(needed))
    chosen = choose(a, ok)
    print('%d of %d objects are vcc\'s (%d compile)' %
          (len(chosen), len(needed), len(ok)))
    make_archives(text, archives, chosen)
    for program in a.programs:
        link(a, text, program, archives, chosen)
    if a.tests and not run_tests(a, a.programs):
        sys.exit(1)


if __name__ == '__main__':
    main()

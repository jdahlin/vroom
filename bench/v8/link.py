#!/usr/bin/env python3
"""
bench/v8/link.py: link and run a d8 whose objects are vcc's where vpp compiles
the TU and the clang build's elsewhere (bench/v8/run.py describes that build).

In build/v8-link/tree it lays out the clang build's object paths (a link to
clang's object, or vcc's), remakes the thin archives and links mksnapshot with
the clang build's command.  mksnapshot then writes embedded.S and snapshot.cc
(it is deterministic: they must equal the clang build's), clang compiles them,
d8 is linked and runs the scripts, whose output must equal the clang d8's.
work/v8-root is only read.

  bench/v8/link.py [-j N] [--timeout S] [--force] [--reuse] [--linker vlink]
                   [--no-compile] [--tree DIR]
                   [--mjsunit STEP]
                   [--only PAT]... [--skip PAT]... [--list FILE] [SCRIPT.js]...

--reuse keeps the vcc objects already built (a newer vpp compiles only what is
missing).  --only and --skip (regular expressions on the object's path) and
--list (a file of object paths) choose the vcc objects, for bisection.
--no-compile takes the objects of an earlier run as they are.
--tree DIR lays out and links the mixed build in DIR instead of
build/v8-link/tree, so that a bisection can run beside a compiling run.
--mjsunit STEP also runs every STEPth test of test/mjsunit (and its wasm
directory) that the clang d8 passes.
--linker vlink links with vcc's linker instead of lld.
"""
import argparse
import concurrent.futures
import filecmp
import json
import os
import re
import shlex
import shutil
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
WORK = os.environ.get('VROOM_WORK') or os.path.join(ROOT, 'work')
BUILD = os.path.join(WORK, 'v8-root', 'v8', 'out', 'clang')
OUT = os.path.join(ROOT, 'build', 'v8-link')
OBJECTS = os.path.join(OUT, 'vcc')
TREE = os.path.join(OUT, 'tree')
CACHE = os.path.join(OUT, 'cache.json')
GENERATED = ('gen/embedded.S', 'gen/snapshot.cc')


def ninja(*args):
    return subprocess.run(['ninja', '-C', BUILD] + list(args), check=True,
                          capture_output=True, text=True).stdout


def compile_commands(commands):
    """{object path: (compiler, source, arguments without -MF, -c and -o)}"""
    out = {}
    for line in commands.splitlines():
        if ' -c ' not in line:
            continue
        words = shlex.split(line)
        if os.path.basename(words[0]) not in ('clang', 'clang++'):
            continue
        args = []
        source = None
        target = None
        rest = iter(words[1:])
        for word in rest:
            if word == '-c':
                source = next(rest)
            elif word == '-o':
                target = next(rest)
            elif word == '-MF':
                next(rest)
            elif word != '-MD':
                args.append(word)
        out[target] = (words[0], source, args)
    return out


def inputs(target):
    """The explicit inputs of a ninja target: its response file."""
    out = []
    for line in ninja('-t', 'query', target).splitlines():
        if line.startswith('  outputs:'):
            break
        word = line.strip()
        if line.startswith('    ') and not word.startswith('|'):
            out.append(word)
    return out


def link_command(commands, target):
    for line in commands.splitlines():
        if '-o "./%s"' % target in line and 'gcc_link_wrapper' in line:
            words = shlex.split(line)
            return words[words.index('--') + 1:]
    sys.exit('no link command for %s' % target)


def compile_one(vpp, target, source, args, timeout):
    path = os.path.join(OBJECTS, target)
    os.makedirs(os.path.dirname(path), exist_ok=True)
    if os.path.exists(path):
        os.remove(path)
    command = ['nice', '-n', '10', vpp] + args + ['-c', source, '-o', path]
    try:
        p = subprocess.run(command, cwd=BUILD, capture_output=True,
                           timeout=timeout)
    except subprocess.TimeoutExpired:
        return False
    return p.returncode == 0


def compile_all(a, commands, targets):
    """The targets that vpp compiles."""
    if a.no_compile:
        with open(CACHE) as f:
            cache = json.load(f)
        return {t for t in targets if t in cache and cache[t]['ok']}
    vpp = os.path.abspath(os.path.join(a.bin_dir, 'vpp'))
    stamp = os.stat(vpp)
    cache = {}
    if os.path.exists(CACHE):
        with open(CACHE) as f:
            cache = json.load(f)
    todo = []
    ok = set()
    for target in targets:
        _, source, args = commands[target]
        if not source.endswith(('.cc', '.cpp', '.c', '.S')):
            continue
        if source in GENERATED:
            continue
        key = [args, stamp.st_size, stamp.st_mtime]
        old = cache.get(target)
        fresh = old is not None and old['key'] == key
        if old is not None and a.reuse and old['ok']:
            fresh = True
        if fresh and not a.force:
            if old['ok']:
                ok.add(target)
        else:
            todo.append((target, source, args, key))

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


class Tree:
    def __init__(self, commands, chosen):
        self.commands = commands
        self.chosen = chosen
        self.archives = {}

    def object(self, target):
        source = os.path.join(BUILD, target)
        if target in self.chosen:
            source = os.path.join(OBJECTS, target)
        place(source, os.path.join(TREE, target))

    def archive(self, target, members):
        for member in members:
            self.object(member)
        path = os.path.join(TREE, target)
        os.makedirs(os.path.dirname(path), exist_ok=True)
        if os.path.exists(path):
            os.remove(path)
        ar = os.path.join(WORK, 'v8-root', 'toolchain', 'bin', 'llvm-ar')
        subprocess.run([ar, '-T', '-S', '-r', '-c', '-D', target] + members,
                       cwd=TREE, check=True)

    def link(self, a, program, command):
        for target in inputs(program):
            if target.endswith('.a'):
                self.archive(target, self.archives[target])
            elif target in GENERATED_OBJECTS:
                continue
            else:
                self.object(target)
        # Rust libraries (rustc's in both builds) are named on the command
        # line, not ninja inputs: the clang build's
        for word in command:
            if word.endswith('.rlib') and not os.path.exists(
                    os.path.join(TREE, word)):
                place(os.path.join(BUILD, word), os.path.join(TREE, word))
        response = os.path.join(TREE, program + '.rsp')
        with open(response, 'w') as f:
            f.write('\n'.join(inputs(program)))
        if a.linker == 'vlink':
            vlink = os.path.abspath(os.path.join(a.bin_dir, 'vlink'))
            command = command + ['--ld-path=' + vlink]
        p = subprocess.run(command, cwd=TREE, capture_output=True, text=True,
                           errors='replace')
        if p.returncode != 0:
            print(p.stderr[-20000:])
            sys.exit('%s: link failed' % program)
        print('%s linked (%s)' % (program, a.linker))


GENERATED_OBJECTS = set()


def run_snapshot(a, commands, text):
    """Run the mixed mksnapshot and compile what it writes with clang, or
    with vpp (--generated vcc)."""
    line = next(x for x in text.splitlines() if './mksnapshot ' in x
                and '--embedded_src' in x)
    words = shlex.split(line)
    args = words[words.index('./mksnapshot'):]
    os.makedirs(os.path.join(TREE, 'gen'), exist_ok=True)
    p = subprocess.run(args, cwd=TREE, timeout=1200)
    if p.returncode != 0:
        sys.exit('mksnapshot: exit %d' % p.returncode)
    for name in GENERATED:
        same = filecmp.cmp(os.path.join(TREE, name),
                           os.path.join(BUILD, name), shallow=False)
        if same:
            print('%s: the same as the clang build\'s' % name)
        else:
            print('%s: DIFFERS from the clang build\'s' % name)
    for target, (compiler, source, args) in commands.items():
        if source not in GENERATED:
            continue
        if target not in GENERATED_OBJECTS:
            continue
        path = os.path.join(TREE, target)
        os.makedirs(os.path.dirname(path), exist_ok=True)
        if os.path.lexists(path):
            os.remove(path)
        if a.generated == 'vcc':
            compiler = os.path.abspath(os.path.join(a.bin_dir, 'vpp'))
        subprocess.run([compiler] + args +
                       ['-c', os.path.join(TREE, source), '-o', path],
                       cwd=BUILD, check=True)
        print('%s: compiled by %s' % (source, a.generated))


def run_scripts(scripts):
    good = True
    for script in scripts:
        results = []
        for build in (BUILD, TREE):
            try:
                p = subprocess.run([os.path.join(build, 'd8'), script],
                                   capture_output=True, text=True,
                                   errors='replace', timeout=120)
                results.append((p.returncode, p.stdout))
            except subprocess.TimeoutExpired:
                results.append((None, 'timeout'))
        name = os.path.basename(script)
        if results[0] == results[1]:
            print('%s: ok' % name)
        else:
            good = False
            print('%s: FAILED (exit %s, clang %s)' %
                  (name, results[1][0], results[0][0]))
            print(results[1][1][-2000:])
    return good


def mjsunit_flags(path):
    flags = []
    with open(path, errors='replace') as f:
        for line in f:
            if line.startswith('// Flags:'):
                flags += line.split(':', 1)[1].split()
    return flags


def mjsunit_status(build, source, test, flags):
    command = [os.path.join(build, 'd8'), '--test'] + flags
    command += [os.path.join(source, 'test', 'mjsunit', 'mjsunit.js'), test]
    try:
        p = subprocess.run(command, cwd=source, capture_output=True,
                           timeout=60)
    except subprocess.TimeoutExpired:
        return None
    return p.returncode


def run_mjsunit(a):
    """Every a.mjsunit-th test of test/mjsunit and its wasm directory: those
    the clang d8 passes must pass."""
    source = os.path.dirname(os.path.dirname(BUILD))
    tests = []
    for directory in ('test/mjsunit', 'test/mjsunit/wasm'):
        names = sorted(os.listdir(os.path.join(source, directory)))
        tests += [os.path.join(directory, n) for n in names
                  if n.endswith('.js') and n != 'mjsunit.js']
    tests = tests[::a.mjsunit]

    def one(test):
        flags = mjsunit_flags(os.path.join(source, test))
        if mjsunit_status(BUILD, source, test, flags) != 0:
            return test, 0, False
        return test, mjsunit_status(TREE, source, test, flags), True

    failed = []
    passed = 0
    with concurrent.futures.ThreadPoolExecutor(a.j) as pool:
        for test, status, counts in pool.map(one, tests):
            if not counts:
                continue
            if status == 0:
                passed += 1
            else:
                failed.append((test, status))
    for test, status in failed:
        print('FAILED %s (exit %s)' % (test, status))
    print('mjsunit: %d passed, %d failed' % (passed, len(failed)))
    return not failed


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


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('scripts', nargs='*')
    ap.add_argument('-j', type=int, default=3)
    ap.add_argument('--timeout', type=int, default=300)
    ap.add_argument('--force', action='store_true')
    ap.add_argument('--reuse', action='store_true')
    ap.add_argument('--mjsunit', type=int, default=0, metavar='STEP')
    ap.add_argument('--no-compile', action='store_true')
    ap.add_argument('--linker', choices=('lld', 'vlink'), default='lld')
    ap.add_argument('--generated', choices=('clang', 'vcc'), default='clang',
                    help='the compiler of what mksnapshot writes')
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

    text = ninja('-t', 'commands', 'd8')
    commands = compile_commands(text)
    tree_commands = {}
    programs = ('mksnapshot', 'd8')
    needed = {}
    archives = {}
    for program in programs:
        for target in inputs(program):
            if target.endswith('.a'):
                archives[target] = inputs(target)
                needed.update(dict.fromkeys(archives[target]))
            else:
                needed[target] = None
    for target in needed:
        if target not in commands:
            sys.exit('no compile command for %s' % target)
        tree_commands[target] = commands[target]
        if commands[target][1] in GENERATED:
            GENERATED_OBJECTS.add(target)
    ok = compile_all(a, commands, [t for t in needed
                                   if t not in GENERATED_OBJECTS])
    chosen = choose(a, ok)
    print('%d of %d objects are vcc\'s (%d compile)' %
          (len(chosen), len(needed), len(ok)))

    tree = Tree(commands, chosen)
    tree.archives = archives
    tree.link(a, 'mksnapshot', link_command(text, 'mksnapshot'))
    run_snapshot(a, tree_commands, text)
    tree.link(a, 'd8', link_command(text, 'd8'))
    scripts = a.scripts or [os.path.join(HERE, 'smoke.js')]
    good = run_scripts([os.path.abspath(s) for s in scripts])
    if a.mjsunit and not run_mjsunit(a):
        good = False
    if not good:
        sys.exit(1)


if __name__ == '__main__':
    main()

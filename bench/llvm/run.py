#!/usr/bin/env python3
"""
bench/llvm/run.py: LLVM trunk (C++17) compiled by vcc, TU by TU, with the
command lines of a clang build.

Source: work/llvm-project (git clone --depth 1 of llvm/llvm-project main);
reference build work/llvm-build/clang, configured with

  cmake -G Ninja -S work/llvm-project/llvm -B work/llvm-build/clang
    -DCMAKE_BUILD_TYPE=Release -DLLVM_TARGETS_TO_BUILD="AArch64;X86"
    -DCMAKE_C_COMPILER=clang-23 -DCMAKE_CXX_COMPILER=clang++-23
    -DCMAKE_CXX_FLAGS=-stdlib=libc++ -DLLVM_ENABLE_LIBCXX=ON
    -DCMAKE_EXPORT_COMPILE_COMMANDS=ON -DLLVM_INCLUDE_BENCHMARKS=OFF
    -DLLVM_ENABLE_ZLIB=OFF -DLLVM_ENABLE_ZSTD=OFF -DLLVM_ENABLE_LIBXML2=OFF
    -DLLVM_ENABLE_TERMINFO=OFF

and built (`ninja llc opt`) so that TableGen's .inc files exist.

Each TU of compile_commands.json is compiled by vpp with clang's arguments
(without the dependency file, CMake's
precompiled header included as a header); the summary groups the failing TUs by their
first error, as bench/v8/run.py does.

  bench/llvm/run.py [-j N] [--timeout S] [--force] [--failing] [--sample N]
                    [-v] [PAT]

Results are cached in build/llvm/cache.json (key: command line, source and
vpp size and mtime); a change to a header alone needs --force.
"""
import argparse
import collections
import concurrent.futures
import importlib.util
import json
import os
import shlex
import subprocess
import sys

B = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
R = os.path.dirname(B)
WORK = os.environ.get('VROOM_WORK') or os.path.join(R, 'work')
BUILD = os.path.join(WORK, 'llvm-build', 'clang')
OUT = os.path.join(R, 'build', 'llvm')
CACHE = os.path.join(OUT, 'cache.json')

spec = importlib.util.spec_from_file_location(
    'cxx_json', os.path.join(B, 'cxx-json.py'))
cj = importlib.util.module_from_spec(spec)
spec.loader.exec_module(cj)


PCH_OUT = os.path.join(OUT, 'pch')


def pch_path(clang_pch):
    """where vcc's own file for CMake's PCH lives (clang's is not readable)"""
    clang_pch = os.path.normpath(os.path.join(BUILD, clang_pch))
    return os.path.join(PCH_OUT, clang_pch.replace('/', '_'))


def commands(pch=False):
    """[(source, is C++, arguments without compiler, -MF and -o, object)];
    pch: CMake's PCHs as the build gives them (vcc's file under PCH_OUT, the
    -emit-pch commands run first), else the header is included textually"""
    with open(os.path.join(BUILD, 'compile_commands.json')) as f:
        entries = json.load(f)
    out = []
    for e in entries:
        words = shlex.split(e['command'])
        compiler = os.path.basename(words[0])
        if "-emit-pch" in words and not pch:
            continue
        # CMake's precompiled headers: clang's PCH is not vcc's, so the
        # header itself is included instead (the same declarations).
        rest = []
        i = 1
        while i < len(words):
            if pch and words[i:i + 2] == ['-Xclang', '-include-pch']:
                rest += ['-include-pch', pch_path(words[i + 3])]
                i += 4
            elif words[i:i + 2] == ['-Xclang', '-include-pch']:
                i += 4
            elif words[i:i + 2] == ['-Xclang', '-include']:
                rest += ['-include', words[i + 3]]
                i += 4
            else:
                rest.append(words[i])
                i += 1
        args = []
        skip = False
        src = e['file']
        for word in rest:
            if skip:
                skip = False
            elif pch and word == '-o':
                skip = True
                args += ['-o', pch_path(words[words.index('-o') + 1])] if \
                    '-emit-pch' in words else []
            elif word in ('-MF', '-o', '-MT', '-c'):
                skip = True
            elif word != '-MD':
                args.append(word)
        out.append((src, '++' in compiler, args, e.get('output')))
    return out


def compile_one(vpp, src, args, timeout):
    obj = os.path.join(OUT, os.path.relpath(src, WORK).replace('/', '_') + '.o')
    cmd = ['nice', '-n', '15', vpp] + args + ['-c', src, '-o', obj]
    if '-emit-pch' in args:  # the PCH itself: its -o is in args
        os.makedirs(PCH_OUT, exist_ok=True)
        cmd = ['nice', '-n', '15', vpp] + args + [src]
    try:
        p = subprocess.run(cmd, cwd=BUILD, capture_output=True, text=True,
                           errors='replace', timeout=timeout)
    except subprocess.TimeoutExpired:
        return {'state': 'timeout'}
    if p.returncode == 0:
        return {'state': 'ok'}
    message, subclause, site, where = cj.first_error(p.stderr)
    if not message:
        lines = p.stderr.strip().splitlines()
        if p.returncode < 0:
            message = 'signal %d' % -p.returncode
        elif lines:
            message = lines[0]
        else:
            message = 'exit %d' % p.returncode
    return {'state': 'error', 'message': message, 'subclause': subclause,
            'site': site, 'where': where}


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('pattern', nargs='?', default='')
    ap.add_argument('-j', type=int, default=8)
    ap.add_argument('--timeout', type=int, default=120)
    ap.add_argument('--force', action='store_true')
    ap.add_argument('-v', action='store_true')
    ap.add_argument('--failing', action='store_true',
                    help='only the TUs that did not compile in the last run '
                    '(their results are refreshed; the others keep theirs)')
    ap.add_argument('--sample', type=int, default=0,
                    help='only every Nth TU (a quick look at the groups)')
    ap.add_argument('--pch', action='store_true',
                    help="CMake's PCHs through vcc's own PCH files, the "
                    '-emit-pch commands run first (doc/PLAN-pch.md)')
    ap.add_argument('--bin-dir', default=os.path.join(R, 'build/linux/src'))
    a = ap.parse_args()
    vpp = os.path.abspath(os.path.join(a.bin_dir, 'vpp'))
    os.makedirs(OUT, exist_ok=True)
    cache = {}
    if os.path.exists(CACHE):
        with open(CACHE) as f:
            cache = json.load(f)
    st = os.stat(vpp)
    todo, results = [], {}
    for number, (src, _, args, _) in enumerate(commands(a.pch)):
        if a.pattern not in src:
            continue
        if a.sample and number % a.sample and '-emit-pch' not in args:
            continue
        if a.failing and cache.get(src, {}).get('result', {}).get(
                'state') == 'ok':
            results[src] = cache[src]['result']
            continue
        s = os.stat(os.path.join(BUILD, src))
        key = json.dumps([args, s.st_size, s.st_mtime, st.st_size,
                          st.st_mtime])
        # a PCH that was deleted is built again, whatever the cache says
        made = None
        if '-emit-pch' in args and '-o' in args:
            made = os.path.join(BUILD, args[args.index('-o') + 1])
        if (not a.force and cache.get(src, {}).get('key') == key and
                (made is None or os.path.exists(made))):
            results[src] = cache[src]['result']
        else:
            todo.append((src, args, key))

    def save():
        with open(CACHE, 'w') as f:
            json.dump(cache, f)

    # the PCHs first: the TUs that use them read the files
    todo.sort(key=lambda t: '-emit-pch' not in t[1])
    with concurrent.futures.ThreadPoolExecutor(a.j) as pool:
        futures = {}
        waited = False
        for src, args, key in todo:
            if '-emit-pch' not in args and futures and not waited:
                concurrent.futures.wait(futures)
                waited = True
            futures[pool.submit(compile_one, vpp, src, args, a.timeout)] = \
                (src, key)
        for n, future in enumerate(concurrent.futures.as_completed(futures)):
            src, key = futures[future]
            results[src] = future.result()
            cache[src] = {'key': key, 'result': results[src]}
            if n % 100 == 99:
                save()
                print('%d/%d' % (n + 1, len(todo)), file=sys.stderr)
    save()

    groups = collections.defaultdict(list)
    for src, result in sorted(results.items()):
        if result['state'] != 'ok':
            head = (result.get('message', result['state']),
                    result.get('site') or '', result.get('where') or '')
            groups[head].append(src)
        if a.v:
            print(src, result)
    ok = sum(r['state'] == 'ok' for r in results.values())
    print('%d of %d TUs compile' % (ok, len(results)))
    for (message, site, where), srcs in sorted(groups.items(),
                                               key=lambda g: -len(g[1])):
        print('%5d  %s  [%s %s]\n       e.g. %s' %
              (len(srcs), message, site, where, srcs[0]))


if __name__ == '__main__':
    main()

#!/usr/bin/env python3
"""PCH through vccd's workers (doc/PLAN-pch.md P2): C++ units that use one
recipe, with different -I, -D and -W, compiled through a private vccd and by
vpp alone: status, diagnostics, objects and depfiles must be the same, and
the units go to a worker.  <10 s."""
import os, subprocess, sys, tempfile, time, argparse

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--bin-dir', default=os.path.join(ROOT, 'build/linux/src'))
    a = ap.parse_args()
    B = a.bin_dir
    T = tempfile.mkdtemp()
    w = lambda n, t: open(os.path.join(T, n), 'w').write(t)
    os.makedirs(os.path.join(T, 'inc1'))
    os.makedirs(os.path.join(T, 'inc2'))
    w('pre.h', '#pragma once\n#define FROM_PRE 1\ntemplate<class T> T twice(T x){return x+x;}\n'
      'struct S { int a; };\n')
    w('inc1/one.h', 'inline int one(){return 1;}\n')
    w('inc2/two.h', 'inline int two(){return 2;}\n')
    w('empty.cxx', '')
    w('a.cpp', '#include "one.h"\nint fa(){return twice(one())+FROM_PRE;}\n')
    w('b.cpp', '#include "two.h"\nint fb(){return twice(two());}\n')
    w('c.cpp', '#ifdef EXTRA\nint fc(){return EXTRA;}\n#endif\nint fd(S s){return s.a;}\n')
    w('d.cpp', 'int unused_var_fn(){int x; return 0;}\nint fe(){return twice(3);}\n')
    base = ['-std=c++17', '-fPIE', '-O1', '-DBASE=1', '-Iinc1']
    sock = os.path.join(T, 's')
    log = open(os.path.join(T, 'log'), 'w+')
    r = subprocess.run([B + '/vpp'] + base + ['-x', 'c++-header', '-include', 'pre.h',
                       'empty.cxx', '-o', 'pre.pch'], cwd=T, capture_output=True, text=True)
    assert r.returncode == 0, r.stderr
    server = subprocess.Popen([B + '/vccd', '--sock', sock, '-j', '4'], stderr=log, cwd='/',
                              env=dict(os.environ, VCC_LOG='1'))
    while not os.path.exists(sock):
        time.sleep(0.02)
    failed = []
    cases = [
        ('a.cpp', ['-Iinc1']),
        ('b.cpp', ['-Iinc2']),
        ('b.cpp', ['-Iinc2', '-Iinc1']),
        ('c.cpp', ['-Iinc1', '-DEXTRA=7']),
        ('d.cpp', ['-Iinc1', '-Wall']),
        ('d.cpp', ['-Iinc1', '-Wno-unused-variable', '-Werror']),
        ('a.cpp', ['-Iinc1', '-DBASE=2']),
        ('b.cpp', ['-Iinc2', '-g']),
        ('a.cpp', ['-Iinc1', '-g', '-O2']),
        ('b.cpp', ['-Iinc2', '-S']),
    ]
    try:
        for i, (src, extra) in enumerate(cases):
            res = []
            for through in (True, False):
                o = os.path.join(T, '%s-%d.o' % ('v' if through else 'r', i))
                d = o + '.d'
                args = ['-std=c++17', '-fPIE', '-O1', '-DBASE=1', '-include-pch', 'pre.pch'] + extra + \
                    ['-MD', '-MF', d, '-MT', 'T'] + ([] if '-S' in extra else ['-c']) + [src, '-o', o]
                p = subprocess.run([B + ('/vcc' if through else '/vpp')] + args, cwd=T,
                                   capture_output=True, text=True,
                                   env=dict(os.environ, VCC_SOCK=sock))
                rd = lambda f: open(f, 'rb').read() if os.path.exists(f) else None
                res.append((p.returncode, p.stderr, rd(o), rd(d)))
            for k, part in enumerate(('status', 'diagnostics', 'object', 'depfile')):
                if res[0][k] != res[1][k]:
                    failed.append((i, part))
                    print('FAIL case %d (%s %s): %s differs' % (i, src, extra, part))
                    if part == 'diagnostics':
                        print(res[0][1][:300], '|', res[1][1][:300])
        # a recipe built through vccd names the client's files, not the
        # server's directory's: header and inputs resolved against the
        # client's cwd (the shim sends it); -UM -DM=1 after -DM=1 in the
        # recipe keeps M defined in a worker
        sub = os.path.join(T, 'sub')
        os.makedirs(sub)
        open(os.path.join(sub, 'h2.hh'), 'w').write('#pragma once\ntemplate<class T> T thrice(T x){return x+x+x;}\n')
        open(os.path.join(sub, 'm.cpp'), 'w').write(
            '#ifndef M\n#error M is not defined\n#endif\nint fm(){return thrice(M);}\n')
        env = dict(os.environ, VCC_SOCK=sock)
        r = subprocess.run([B + '/vcc', '-std=c++17', '-DM=1', '-c', '-x', 'c++-header', 'h2.hh', '-o', 'h2.pch'],
                           cwd=sub, capture_output=True, text=True, env=env)
        recipe = open(os.path.join(sub, 'h2.pch')).read() if r.returncode == 0 else ''
        sub_real = os.path.realpath(sub)
        if 'header %s/h2.hh\n' % sub_real not in recipe or 'input' not in recipe or \
                any(l.split(' ', 4)[-1][:1] != '/' for l in recipe.splitlines() if l.startswith('input ')):
            failed.append('recipe through vccd')
            print('FAIL recipe through vccd', r.stderr[:200], recipe[:300])
        for flags in (['-UM', '-DM=1'], ['-DM=1']):
            r = subprocess.run([B + '/vcc', '-std=c++17', '-include-pch', 'h2.pch'] + flags + ['-c', 'm.cpp', '-o', 'm.o'],
                               cwd=sub, capture_output=True, text=True, env=env)
            if r.returncode != 0:
                failed.append('unit %s' % flags)
                print('FAIL unit', flags, r.stderr[:300])
        time.sleep(0.2)
        text = open(os.path.join(T, 'log')).read()
        by = text.count('compiled by a worker')
        print('%d cases, %d by a worker, %d workers started' % (len(cases), by, text.count('started')))
        if by < 1:
            failed.append('no worker')
    finally:
        server.terminate()
    print('%d failed' % len(failed))
    sys.exit(1 if failed else 0)


main()

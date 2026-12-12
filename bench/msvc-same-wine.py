#!/usr/bin/env python3
"""vpp-self.exe (vcc built for x86_64-pc-windows-msvc, run under Wine) against the Linux-hosted vpp on
src/test/cxx/run and src/test/vcc: the same object bytes (or the same refusal) per test."""
import argparse, glob, os, subprocess, sys
from concurrent.futures import ThreadPoolExecutor

R = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))


def flags(root, host):
    inc = [f'{root}/build/msvc-libcxx/v1', '/usr/lib/llvm-23/lib/clang/23/include'] + [f'{root}/build/msvc-win/{i}' for i in range(5)]
    if host == 'wine':
        inc = [i if i.startswith(root) is False else i for i in inc]
        inc = ['Z:' + i for i in inc]
    out = ['--target=x86_64-pc-windows-msvc', '-std=gnu++23', '-w']
    for i in inc:
        out += ['-isystem', i]
    return out


def run(cmd):
    p = subprocess.run(cmd, capture_output=True, timeout=300)
    return p.returncode


def main():
    a = argparse.ArgumentParser(description=__doc__)
    a.add_argument('--self', default='/tmp/claude-1000/self/vpp-self.exe')
    a.add_argument('-j', type=int, default=6)
    a.add_argument('-n', type=int, default=200)
    a.add_argument('-O', default='1')
    a.add_argument('--suite', default='cxx/run')
    a.add_argument('--ext', default='cpp')
    a.add_argument('pattern', nargs='?', default='')
    o = a.parse_args()
    tests = sorted(glob.glob(f'{R}/src/test/{o.suite}/*{o.pattern}*.' + o.ext))
    # (a path in the object: __FILE__ and assert differ between Z:/... and /...; the Arm headers are not this target's)
    tests = [t for t in tests if not any(k in open(t, errors='replace').read() for k in ('__FILE__', 'assert', 'source_location', 'arm_neon.h', 'arm_acle.h', 'arm_sve.h'))]
    step = max(1, len(tests) // o.n)
    tests = tests[::step]
    tmp = '/tmp/claude-1000/same'
    os.makedirs(tmp, exist_ok=True)

    def one(t):
        n = os.path.basename(t)[:-4]
        x, y = f'{tmp}/{n}.w.obj', f'{tmp}/{n}.l.obj'
        for f in (x, y):
            if os.path.exists(f):
                os.unlink(f)
        base = ['-x', 'c++' if o.ext == 'cpp' else 'c', f'-O{o.O}', '-c']
        rw = run(['wine', o.self] + flags(R, 'wine') + base + ['Z:' + t, '-o', 'Z:' + x])
        rl = run([f'{R}/build/linux/src/vpp'] + flags(R, 'linux') + base + [t, '-o', y])
        if (rw == 0) != (rl == 0):
            return n, f'exit {rw} vs {rl}'
        if rl == 0 and open(x, 'rb').read() != open(y, 'rb').read():
            return n, 'objects differ'
        return n, None

    bad = 0
    with ThreadPoolExecutor(o.j) as ex:
        for n, why in ex.map(one, tests):
            if why:
                bad += 1
                print('DIFF', n, why)
    print(f'msvc-same-wine: {len(tests)} tests, {bad} differ')
    return 1 if bad else 0


sys.exit(main())

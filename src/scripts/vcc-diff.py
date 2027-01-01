#!/usr/bin/env python3
"""vcc-diff.py: preprocessor parity with clang over the kernel TUs.

  src/scripts/vcc-diff.py ref [-j N]          clang -E -P for every C TU -> work/ppref/
  src/scripts/vcc-diff.py cmp [-j N] [PAT]    v++ --cmp against the references
  src/scripts/vcc-diff.py text [-j N] [PAT]   v++ -E -P byte for byte against the references
  src/scripts/vcc-diff.py textc [-j N] [PAT]  the same with -C, clang run alongside
  src/scripts/vcc-diff.py lines [-j N] [PAT]  -E without -P (line markers) vs clang run alongside
  src/scripts/vcc-diff.py args TU             the clang argv for one TU (for vxx)
  src/scripts/vcc-diff.py batch [-j N] [--cmp] [PAT]
                                        all TUs in one vxx process (v++ --batch)

TUs come from work/build-o0/**/.*.o.cmd (savedcmd_X := ...); each command
runs in work/build-o0.  The comparison is a token stream (kind, spelling),
done by vxx itself (it lexes the reference with vcc's lexer).

--bin-dir DIR runs the tools from DIR instead of build/src,
e.g. build/src-asan or build/src-tsan (AGENTS.md, "Sanitizers").
"""
import glob, os, re, shlex, subprocess, sys, tempfile
from multiprocessing import Pool
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from work_dir import build_dir, llvm_bin, work_dir
LINUX = sys.platform == 'linux'
WORK = work_dir()
R = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
B = f"{WORK}/build-{'linux' if LINUX else 'o0'}"	# the kernel's tree
REF = f"{WORK}/ppref{'-linux' if LINUX else ''}"
CL = llvm_bin() + '/clang'

# (sys.argv stays as it is: a worker that is spawned reads it again)
ARGS = sys.argv[1:]
BIN = build_dir()
if '--bin-dir' in ARGS:
    k = ARGS.index('--bin-dir'); BIN = os.path.abspath(ARGS[k+1]); del ARGS[k:k+2]
VXX = f'{BIN}/vcc'

def tu_args(cmd):
    """(object, clang args without -c/-E/-o/-MMD) for a C TU, a .S file, or a
    cpp run over a linker script / device tree (kbuild's -E commands)."""
    line = open(cmd, errors='replace').readline()
    m = re.match(r'savedcmd_(\S+) := (.*)', line)
    if not m: return None
    a = shlex.split(m.group(2).split(' ; ')[0])
    if not a or not re.search(r'\.(c|S|dts)$', a[-1]): return None
    if '-c' not in a and '-E' not in a: return None
    a = [x for x in a[1:] if not x.startswith('-Wp,-MMD') and x not in ('-c', '-E')]
    if '-o' in a: i = a.index('-o'); a = a[:i] + a[i+2:]
    return m.group(1), a

def tus(pat=None):
    out = []
    cmds = []
    for d, dirs, files in os.walk(B):	# no symlinks: build-o0/source leads to other trees
        cmds += [f'{d}/{f}' for f in files if f.startswith('.') and f.endswith('.cmd')]
    for c in sorted(cmds):
        t = tu_args(c)
        if t and (not pat or re.search(pat, t[0])): out.append(t)
    return out

def refname(obj): return f'{REF}/{obj.replace("/", "__")}.i'

def mkref(t):
    obj, a = t
    p = subprocess.run([CL] + a + ['-E', '-P', '-o', refname(obj)], cwd=B, capture_output=True, text=True)
    return obj, p.returncode, p.stderr[-300:]

def cmp(t):
    obj, a = t
    p = subprocess.run([VXX, '--cmp', refname(obj)] + a, cwd=B, capture_output=True, text=True)
    return obj, p.returncode, (p.stdout + p.stderr)[-1500:]

def dm(t, fl=('-dM', '-E')):
    """-dM: the macro table at the end of the TU, bytes vs clang (deps: -M, -MM -MP)"""
    obj, a = t
    r = [subprocess.run([x] + a + list(fl), cwd=B, capture_output=True) for x in (CL, VXX)]
    if r[0].stdout == r[1].stdout: return obj, 0, ''
    import difflib
    d = difflib.unified_diff(r[0].stdout.decode(errors='replace').splitlines(),
                             r[1].stdout.decode(errors='replace').splitlines(), 'clang', 'v++', n=0, lineterm='')
    return obj, 1, '\n'.join(list(d)[:12]) + r[1].stderr.decode(errors='replace')[-300:]

def deps(t):
    """-M and -MM -MP -MQ: the rules byte for byte, else the same files after
    normalising paths (clang also lists a guard-skipped header under each
    spelling it was included by; vxx under the first only)"""
    obj, a = t
    for fl in (('-E', '-M'), ('-E', '-MM', '-MP', '-MQ', '$(obj)/x.o')):
        r = [subprocess.run([x] + a + list(fl), cwd=B, capture_output=True) for x in (CL, VXX)]
        if r[0].stdout == r[1].stdout: continue
        def files(b):
            w = b.decode(errors='replace').replace('\\\n', ' ').split('\n')[0].split()[1:]
            return list(dict.fromkeys(os.path.normpath(os.path.join(B, f)) for f in w))
        if files(r[0].stdout) != files(r[1].stdout) or r[0].stdout.count(b'\n\n') != r[1].stdout.count(b'\n\n'):
            return dm(t, fl)
    return obj, 0, ''

def hdr(t):
    """-H: the include tree on stderr, lines starting with '.', vs clang"""
    obj, a = t
    r = [subprocess.run([x] + a + ['-E', '-H', '-o', '/dev/null'], cwd=B, capture_output=True) for x in (CL, VXX)]
    h = [[l for l in x.stderr.decode(errors='replace').splitlines() if l.startswith('.')] for x in r]
    if h[0] == h[1]: return obj, 0, ''
    import difflib
    return obj, 1, '\n'.join(list(difflib.unified_diff(h[0], h[1], 'clang', 'v++', n=0, lineterm=''))[:12])

def text(t):
    """-E -P output byte for byte vs the clang reference (spacing, indentation, lines)"""
    obj, a = t
    if not os.path.exists(refname(obj)): return obj, 0, ''	# clang failed too (modpost)
    r = subprocess.run([VXX] + a + ['-E', '-P'], cwd=B, capture_output=True)
    ref = open(refname(obj), 'rb').read()
    if r.stdout == ref: return obj, 0, ''
    import difflib
    d = difflib.unified_diff(ref.decode(errors='replace').splitlines(), r.stdout.decode(errors='replace').splitlines(),
                             'clang', 'v++', n=0, lineterm='')
    return obj, 1, '\n'.join(list(d)[:12]) + r.stderr.decode(errors='replace')[-300:]

def textc(t, fl=('-E', '-P', '-C')):
    """-E -P -C: with comments, byte for byte vs clang run now"""
    obj, a = t
    r = [subprocess.run([x] + a + list(fl), cwd=B, capture_output=True) for x in (CL, VXX)]
    if r[0].returncode: return obj, 0, ''
    if r[0].stdout == r[1].stdout: return obj, 0, ''
    import difflib
    d = difflib.unified_diff(r[0].stdout.decode(errors='replace').splitlines(),
                             r[1].stdout.decode(errors='replace').splitlines(), 'clang', 'v++', n=0, lineterm='')
    return obj, 1, '\n'.join(list(d)[:12]) + r[1].stderr.decode(errors='replace')[-300:]

def lines(t):
    """-E without -P: line markers and blank lines byte for byte vs clang run now"""
    return textc(t, ('-E',))

def dd(t):
    """-dD: the #define/#undef lines of -E -P -dD, in order, vs clang (the
    rest of the text is what cmp checks)"""
    obj, a = t
    r = [subprocess.run([x] + a + ['-E', '-P', '-dD'], cwd=B, capture_output=True) for x in (CL, VXX)]
    h = [[l for l in x.stdout.decode(errors='replace').splitlines() if l.startswith(('#define ', '#undef '))] for x in r]
    if h[0] == h[1]: return obj, 0, ''
    import difflib
    return obj, 1, '\n'.join(list(difflib.unified_diff(h[0], h[1], 'clang', 'v++', n=0, lineterm=''))[:12])

if __name__ == '__main__':
    av = [a for a in ARGS if a not in ('--kernel', '--cmp')]; j = 6
    if '-j' in av: k = av.index('-j'); j = int(av[k+1]); del av[k:k+2]
    mode = av[0]; pat = av[1] if len(av) > 1 else None
    if mode == 'args':
        for obj, a in tus(pat): print(shlex.join(a)); break
        sys.exit(0)
    ts = tus(pat)
    if '--kernel' in ARGS: ts = [t for t in ts if not t[0].startswith('scripts/')]
    if mode == 'dm': ts = [t for t in ts if t[1][-1].endswith('.c')]	# .S: clang's -dM drops macros
    if mode == 'batch':
        jf = f'{tempfile.gettempdir()}/vcc-batch-{os.getpid()}.jobs'
        try:
            with open(jf, 'w') as f:
                for obj, a in ts: f.write('\x1f'.join([refname(obj)] + a) + '\n')
            r = subprocess.run([VXX, '--batch', jf, '-j', str(j), '-C', B] + (['--cmp'] if '--cmp' in ARGS else []))
        finally:
            os.unlink(jf)
        sys.exit(r.returncode)
    if mode == 'ref': os.makedirs(REF, exist_ok=True)
    with Pool(j) as pool:
        res = pool.map({'ref': mkref, 'dm': dm, 'deps': deps, 'hdr': hdr, 'dd': dd, 'text': text, 'textc': textc, 'lines': lines}.get(mode, cmp), ts, chunksize=4)
    bad = [r for r in res if r[1]]
    for obj, rc, err in bad[:20]:
        print(f'--- {obj} (rc {rc})\n{err}')
    print(f'{len(res) - len(bad)}/{len(res)} ok')

#!/usr/bin/env python3
"""vcc-pic.py: GOT and TLS use per code model (-fno-pic, -fPIE, -fPIC, the hosted
default) checked against clang: for every C file in src/test/pic, the
symbols with GOT or TLS relocations and the relocation types in each object must
match clang -c's, and so must the type, binding and visibility of the named
symbols (STT_GNU_IFUNC for ifunc); visibility* files run under each -fvisibility=
(and the C++ one with -fvisibility-inlines-hidden, against clang++) (<1 s)."""
import glob, os, re, subprocess, sys, tempfile
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from hostenv import llvm, BUILD
R = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
VPP = os.path.join(os.environ.get('VCC_BIN') or BUILD, 'vpp')
CL, CXX, RE = llvm('clang'), llvm('clang++'), llvm('llvm-readelf')

def relocs(o):
    out = subprocess.run([RE, '-r', o], capture_output=True, text=True, check=True).stdout
    s = set()
    for l in out.splitlines():
        m = re.match(r'\s*[0-9a-f]+\s+[0-9a-f]+\s+(R_AARCH64_\w+)\s+[0-9a-f]+\s+(\S+)', l)
        if m and ('GOT' in m.group(1) or 'TLS' in m.group(1)): s.add((m.group(1), m.group(2)))
    return s

def syms(o):
    out = subprocess.run([RE, '-s', o], capture_output=True, text=True, check=True).stdout
    s = set()
    for l in out.splitlines():
        x = l.split()
        if len(x) == 8 and x[0].endswith(':') and x[3] not in ('SECTION', 'FILE') and not x[7].startswith('.L') and not x[7].startswith('$'):
            s.add((x[7], x[3], x[4], x[5]))
    return s

VIS = [f'{p} -fvisibility={v}' for p in ('-fPIC', '-fPIE', '-fno-pic') for v in ('hidden', 'protected', 'default', 'internal')]
VISXX = VIS + [f'{p} -fvisibility-inlines-hidden{v}' for p in ('-fPIC', '-fno-pic') for v in ('', ' -fvisibility=hidden', ' -fno-visibility-inlines-hidden')]
TLSM = [f'{p} -ftls-model={m}' for p in ('-fPIC', '-fno-pic') for m in ('global-dynamic', 'local-dynamic', 'initial-exec', 'local-exec')]
bad = ok = 0
with tempfile.TemporaryDirectory() as t:
    for f in sorted(glob.glob(f'{R}/src/test/pic/*.c') + glob.glob(f'{R}/src/test/pic/*.cpp')):
        cxx = f.endswith('.cpp')
        base = os.path.basename(f)
        extra = TLSM if 'tls' in base else VISXX if cxx else VIS if base.startswith('visibility') else []
        for mode in ['-fno-pic', '-fPIE', '-fPIC', '-fpie', '-fpic', None] + extra:
            mode = mode.split() if mode else []
            fl = ['--target=aarch64-linux-gnu', '-O0' if cxx else '-O2', '-c', f] + mode + (['-std=c++20'] if cxx else [])
            subprocess.run([CXX if cxx else CL] + fl + ['-o', f'{t}/c.o'], check=True)
            r = subprocess.run([VPP] + (['-x', 'c++'] if cxx else []) + fl + ['-o', f'{t}/v.o'], capture_output=True, text=True)
            if r.returncode:
                print('FAIL', os.path.basename(f), ' '.join(mode), r.stderr[:200]); bad += 1; continue
            a, b = relocs(f'{t}/c.o') | syms(f'{t}/c.o'), relocs(f'{t}/v.o') | syms(f'{t}/v.o')
            if a != b:
                bad += 1
                print('DIFF', os.path.basename(f), ' '.join(mode) or '(default)', 'clang only:', sorted(a - b), 'vcc only:', sorted(b - a))
            else: ok += 1
# Check the section and its write permission as well as relocations: an absolute
# pointer in .rodata prevents a PIE link even when the relocation kind is right.
def object_sections(obj):
    import struct
    data = open(obj, 'rb').read()
    shoff = struct.unpack_from('<Q', data, 40)[0]
    shsize, count, strings = struct.unpack_from('<HHH', data, 58)
    sh = [struct.unpack_from('<IIQQQQIIQQ', data, shoff + i * shsize) for i in range(count)]
    names = sh[strings]
    def name(off, table):
        start = table[4] + off
        return data[start:data.index(b'\0', start)].decode()
    result = {}
    for sec in sh:
        if sec[1] != 2:
            continue
        for off in range(sec[4], sec[4] + sec[5], sec[9]):
            stname, info, other, index, value, size = struct.unpack_from('<IBBHQQ', data, off)
            if (info & 15) == 1 and index and index < count:
                target = sh[index]
                result[name(stname, sh[sec[6]])] = (name(target[0], names), target[2] & 1)
    return result

with tempfile.TemporaryDirectory() as t:
    source = f'{R}/src/test/pic/const-reloc.c'
    for target in ('aarch64-linux-gnu', 'x86_64-linux-gnu'):
        for mode in ('-fno-pic', '-fPIE', '-fPIC'):
            for sections in ([], ['-fdata-sections']):
                for assembly in (False, True):
                    tag = f'relro/{target}/{mode}/{bool(sections)}/{"asm" if assembly else "obj"}'
                    flags = [f'--target={target}', '-O2', mode] + sections
                    subprocess.run([CL] + flags + ['-c', source, '-o', f'{t}/c.o'], check=True)
                    r = subprocess.run([VPP] + flags + (['-S', source, '-o', f'{t}/v.s'] if assembly else ['-c', source, '-o', f'{t}/v.o']), capture_output=True, text=True)
                    if r.returncode == 0 and assembly:
                        r = subprocess.run([CL, f'--target={target}', '-c', f'{t}/v.s', '-o', f'{t}/v.o'], capture_output=True, text=True)
                    if r.returncode:
                        print('FAIL', tag, r.stderr[:200]); bad += 1; continue
                    a, b = object_sections(f'{t}/c.o'), object_sections(f'{t}/v.o')
                    if a != b:
                        print('FAIL', tag, 'clang:', a, 'vcc:', b); bad += 1
                    else:
                        ok += 1
print(f'vcc-pic: {ok} pass, {bad} fail')
sys.exit(1 if bad else 0)

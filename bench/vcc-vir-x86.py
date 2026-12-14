#!/usr/bin/env python3
"""Require real x86 VIR lowering and SSE2 vectorization, then run both assembly
and vpp's own object output; then the C++ direct builder's regressions
(src/test/cxx/vir-direct).  No work/ inputs.  --bin-dir selects the compiler.
"""
import argparse
import os
from pathlib import Path
import re
import subprocess
import tempfile

from hostenv import BUILD, llvm

ROOT = Path(__file__).resolve().parent.parent
ap = argparse.ArgumentParser(description=__doc__)
ap.add_argument('--bin-dir', default=os.environ.get('VCC_BIN', BUILD))
a = ap.parse_args()
vpp = str(Path(a.bin_dir).resolve() / 'vpp')
source = ROOT / 'src/test/vcc/vir_x86_leaf.c'
resource = subprocess.check_output([llvm('clang'), '-print-resource-dir'], text=True).strip()
flags = ['--target=x86_64-linux-gnu', '-ffp-contract=off', '-fno-pie', '-isystem', resource + '/include']
# Shared loop/join regressions use the native Linux C library headers.
if Path('/usr/include/x86_64-linux-gnu').is_dir():
    flags += ['-isystem', '/usr/include/x86_64-linux-gnu', '-isystem', '/usr/include']
required = {'vx_shift', 'vx_stack', 'vx_fp', 'vx_rotate', 'vx_f32', 'vx_f64', 'vx_i32', 'vx_sum', 'vx_series', 'vx_division', 'vx_srem', 'vx_udiv64', 'vx_udiv32', 'vx_index_reuse', 'vx_index_siblings', 'vx_index_loop'}
vector = {'vx_f32': 'mulps', 'vx_f64': 'mulpd', 'vx_i32': 'paddd', 'vx_sum': 'paddq', 'vx_series': 'paddq'}
env = dict(os.environ, VCC_THREADS='1')
# VIR's checks and reports (doc/OPTIMIZATION.md): -O2 and -O3 both run the vectorizer
aids = ['-fvir-verify', '-fvir-report', '-fvir-check', '-fvir-vectorize-report']

# a transfer to another function: a call, or the jmp a call in tail position is (not to a .L label)
TRANSFER = r'\b(?:call\w*|jmp(?=\s+[A-Za-z_]))\s+'

def run(cmd, **kw):
    p = subprocess.run(cmd, capture_output=True, text=True, timeout=60, **kw)
    if p.returncode:
        raise SystemExit(f'failed ({p.returncode}): {" ".join(map(str, cmd))}\n{p.stdout}{p.stderr}')
    return p

with tempfile.TemporaryDirectory(prefix='vcc-vir-x86-') as tmp:
    d = Path(tmp)
    ref = d / 'ref'
    run([llvm('clang'), *flags, '-O2', str(source), '-no-pie', '-o', str(ref)])
    expected = run([str(ref)]).stdout
    for lvl in ('-O3', '-O2'):
        testenv = env
        asm = d / f'vec{lvl}.s'
        p = run([vpp, *flags, lvl, *aids, '-S', str(source), '-o', str(asm)], env=testenv)
        lowered = set(re.findall(r'vir: (\w+): lowered,', p.stderr))
        if not required <= lowered:
            raise SystemExit(f'not lowered: {sorted(required - lowered)}\n{p.stderr}')
        if 'verifier failures' in p.stderr or 'allocation check:' in p.stderr:
            raise SystemExit(f'incorrect fallback or invalid VIR:\n{p.stderr}')
        threaded = d / 'threaded.s'
        run([vpp, *flags, lvl, *aids, '-S', str(source), '-o', str(threaded)],
            env=dict(testenv, VCC_THREADS='6'))
        if threaded.read_bytes() != asm.read_bytes():
            raise SystemExit('assembly differs with six emitter threads')
        text = asm.read_text()
        index_body = text.split('vx_index_reuse:\n', 1)[1].split('.Lfunc_end', 1)[0]
        if len(re.findall(r'imulq\s+\$80,', index_body)) > 1:
            raise SystemExit('repeated row index multiplication across dominated blocks')
        if lvl == '-O2':
            # The allocator's map and probes (-fvir-map, -fvir-probe) observe the
            # final allocation; -fvir-map-function must never change the code of
            # another function.  Exercise probes through both assemblers.
            baseline = d / 'diagnostic-base.o'
            run([vpp, *flags, lvl, '-c', str(source), '-o', str(baseline)], env=testenv)
            for mode in ('filtered', 'map', 'probe'):
                dflags = ['-fvir-map', '-fvir-probe=' + ('255' if mode == 'probe' else '0'),
                          '-fvir-map-function=' + ('absent_function' if mode == 'filtered' else 'vx_stack')]
                mapped = d / (mode + '.s')
                diagnostic = run([vpp, *flags, lvl, *dflags, '-S', str(source), '-o', str(mapped)], env=testenv)
                objfile = d / (mode + '.o')
                run([vpp, *flags, lvl, *dflags, '-c', str(source), '-o', str(objfile)], env=testenv)
                if mode == 'filtered':
                    if mapped.read_bytes() != asm.read_bytes() or objfile.read_bytes() != baseline.read_bytes():
                        raise SystemExit('-fvir-map-function changed unselected code')
                elif '# vl-site' not in mapped.read_text() or 'vl-function vx_stack ' not in diagnostic.stderr:
                    raise SystemExit('missing allocator site/decision mapping')
                for inp in (mapped, objfile):
                    exe = d / 'diagnostic-run'
                    run([llvm('clang'), '-no-pie', str(inp), '-o', str(exe)])
                    if run([str(exe)]).stdout != expected:
                        raise SystemExit('allocator diagnostics changed program results')
        for name, opcode in vector.items():
            body = text.split(name + ':\n', 1)[1].split('.Lfunc_end', 1)[0]
            if opcode not in body:
                raise SystemExit(f'{name}: missing {opcode}')
        for obj in (False, True):
            inp = asm
            if obj:
                inp = d / 'own.o'
                run([vpp, *flags, lvl, *aids, '-c', str(source), '-o', str(inp)], env=testenv)
            exe = d / 'run'
            run([llvm('clang'), '-no-pie', str(inp), '-o', str(exe)])
            if run([str(exe)]).stdout != expected:
                raise SystemExit('output differs from clang')
    for filename, required_more, packed in (
        ('vir_break_dup.c', {'run'}, {}),
        ('vir_loop_rotate.c', {'sum', 'nest', 'skips', 'twoways', 'str', 'middle', 'counted'}, {}),
        ('vir_join_dup.c', {'search', 'chain', 'onearm', 'cmp1', 'cmp2'}, {}),
        ('vir_low32.c', {'lowloop', 'wideloop', 'lowselect', 'wideselect', 'narrowarg', 'widearg'}, {}),
        ('vir_x86_scratch.c', {'rotate', 'negd', 'absd', 'negf', 'absf'}, {}),
        ('vir_x86_frame.c', {'frames', 'pressure', 'callee'}, {}),
        ('vir_record_words.c', {'token_copy', 'wrapper', 'produce', 'adjusted', 'rotate', 'read_old'}, {}),
        ('vir_byte_or.c', {'one_vector', 'with_tail', 'short_scan', 'volatile_scan', 'mutating_scan'}, {}),
        ('vir_x86_cmpmem.c', {'left', 'right', 'full32', 'sign8', 'zero8', 'sign16', 'indexed', 'keep', 'vol', 'outside', 'narrow'}, {}),
        ('vir_x86_testmem.c', {'flag8', 'flag16', 'flag32', 'flag64', 'indexed', 'branch8', 'vol', 'sign', 'shared', 'sharedmask', 'member', 'keep'}, {}),
        ('vir_x86_blocks.c', {'copy1', 'copy24', 'copy127', 'copy128', 'copy129', 'zero24', 'zero256', 'zero257', 'zero_local', 'readbyte', 'frame_words', 'frame_test', 'dynamic', 'nonzero', 'lowzero'}, {}),
        ('vir_x86_ext.c', {'clean', 'trim', 'mask', 'signedload', 'fromcall'}, {}),
        ('vir_x86_select.c', {'choose', 'uchoose', 'keep', 'boolean', 'pointer'}, {}),
        ('vir_x86_bytes.c', {'be16', 'be32', 'signed32', 'signedlow32', 'signedvol32', 'be64', 'be48', 'offset32', 'bev64', 'indexed16', 'indexed32', 'bev16', 'signed16', 'changed'}, {}),
        ('vir_x86_inline.c', {'work'}, {}),
        ('vir_inline_context.c', {'wrapped', 'layer1', 'layer2', 'constant0', 'constant1', 'general', 'ignored0', 'ignored1'}, {}),
        ('vir_inline_large.c', {'helper', 'large', 'reference'}, {}),
        ('vir_short_memcmp.c', {'word', 'reversed', 'ordered', 'changed', 'narrowed'}, {}),
        ('vir_slot_width.c', {'mix32', 'signed32', 'mix16', 'mix8', 'loop32'}, {}),
        ('vir_pointer_load.c', {'chain', 'bits', 'mixed', 'alias', 'across', 'volatile_root'}, {}),
        ('vir_x86_nsw_index.c', {'be16p', 'be16cast', 'be32cast', 'be64cast', 'load4signed', 'store4signed', 'shared', 'keep_input', 'rawshift', 'vol', 'min32', 'min64', 'clean16', 'clean8', 'change', 'pressure_indices'}, {}),
        ('vir_x86_index.c', {'load8', 'load4', 'load2', 'load1', 'store8', 'store4', 'cast8', 'cast4', 'cast2', 'caststore4', 'castmod', 'cast3', 'sharedcast'}, {}),
        ('vir_vector_stride.c', {'stride', 'intstride', 'wide', 'reverse', 'ordered', 'residue', 'gather', 'carry', 'chain', 'maxval', 'maxindex', 'lastnegative'}, {'stride': 'mulps', 'intstride': 'mulps', 'reverse': 'addpd', 'ordered': 'mulps', 'residue': 'addps', 'gather': 'mulps', 'carry': 'mulps'}),
        ('vir_x86_dispatch.c', {'dense', 'byte_switch', 'signed_range', 'high', 'shigh', 'atom'}, {}),
        ('vir_x86_tls.c', {'tls_member', 'tls_update'}, {}),
        ('vir_x86_computed_goto.c', {'dispatch'}, {}),
        ('vir_x86_cas.c', {'cas32', 'cas64', 'fetch_update'}, {}),
        ('vir_x86_asm_barrier.c', {'keep', 'check', 'spin', 'breakpoint'}, {'check': 'ud2', 'spin': 'pause', 'breakpoint': 'int3'}),
        ('vir_x86_struct_call.c', {'swap_pair', 'change_mixed', 'crowded', 'change_large', 'separate', 'main'}, {}),
        ('vir_x86_calls.c', {'ints', 'floats', 'caller', 'indirect', 'variadic_caller'}, {}),
        ('vir_x86_vectors.c', {'eq', 'ne', 'lt', 'le', 'gt', 'ge', 'compare', 'mul', 'cvt', 'cvt64', 'negate'},
         {'eq': 'cmpps', 'ne': 'cmpps', 'lt': 'cmpps', 'le': 'cmpps', 'gt': 'cmpps', 'ge': 'cmpps',
          'mul': 'pmuludq', 'cvt': 'cvtdq2ps', 'cvt64': 'unpcklpd', 'negate': 'psllq'})):
        extra = source.with_name(filename)
        run([llvm('clang'), *flags, '-O2', str(extra), '-no-pie', '-o', str(ref)])
        extra_expected = run([str(ref)]).stdout
        for lvl in ('-O3', '-O2'):
            testenv = env
            asm = d / 'extra.s'
            p = run([vpp, *flags, lvl, *aids, '-S', str(extra), '-o', str(asm)], env=testenv)
            lowered = set(re.findall(r'vir: (\w+): lowered,', p.stderr))
            if not required_more <= lowered or 'verifier failures' in p.stderr or 'allocation check:' in p.stderr:
                raise SystemExit(f'{filename}: missing {required_more-lowered} or invalid VIR\n{p.stderr}')
            threaded = d / 'extra-threaded.s'
            run([vpp, *flags, lvl, *aids, '-S', str(extra), '-o', str(threaded)],
                env=dict(testenv, VCC_THREADS='6'))
            if threaded.read_bytes() != asm.read_bytes():
                raise SystemExit(f'{filename}: assembly differs with six emitter threads')
            if filename == 'vir_x86_struct_call.c':
                body = asm.read_text().split('separate:\n', 1)[1].split('.Lfunc_end', 1)[0]
                if 'movups' in body or 'rep movs' in body:
                    raise SystemExit('separate: incoming by-value arguments were copied again')
            if filename == 'vir_record_words.c':
                text = asm.read_text()
                body = text.split('token_copy:\n', 1)[1].split('.Lfunc_end', 1)[0]
                if '%rsp' in body or '%rbp' in body:
                    raise SystemExit('token_copy: ABI words still round-trip through a temporary')
                body = text.split('wrapper:\n', 1)[1].split('.Lfunc_end', 1)[0]
                if not re.search(TRANSFER + r'produce\b', body) or 'movups' in body:
                    raise SystemExit('wrapper: expected a forwarded result buffer')
            if filename == 'vir_byte_or.c':
                for name in required_more:
                    body = asm.read_text().split(name + ':\n', 1)[1].split('.Lfunc_end', 1)[0]
                    wide = re.search(r'movups\s+[^\n]*\([^)]*\),', body)
                    if bool(wide) != (name in ('one_vector', 'with_tail')):
                        raise SystemExit(f'{name}: unexpected byte reduction load width')
            if filename == 'vir_short_memcmp.c':
                for name in required_more:
                    body = asm.read_text().split(name + ':\n', 1)[1].split('.Lfunc_end', 1)[0]
                    if ('memcmp' in body) != (name in ('ordered', 'narrowed')):
                        raise SystemExit(f'{name}: unexpected memcmp lowering')
            if filename == 'vir_slot_width.c':
                for name in ('mix32', 'signed32', 'mix16', 'mix8'):
                    body = asm.read_text().split(name + ':\n', 1)[1].split('.Lfunc_end', 1)[0]
                    if '%rsp' in body or '%rbp' in body:
                        raise SystemExit(f'{name}: mixed-width integer stores prevented slot promotion')
            if filename == 'vir_inline_large.c':
                body = asm.read_text().split('large:\n', 1)[1].split('.Lfunc_end', 1)[0]
                if not re.search(TRANSFER + r'helper\b', body):
                    raise SystemExit('large: once-only bonus copied an oversized helper into a large caller')
            if filename == 'vir_x86_inline.c':
                body = asm.read_text().split('work:\n', 1)[1].split('.Lfunc_end', 1)[0]
                if re.search(TRANSFER, body):
                    raise SystemExit('work: single-call helper was not inlined')
            if filename == 'vir_inline_context.c':
                bodies = {name: asm.read_text().split(name + ':\n', 1)[1].split('.Lfunc_end', 1)[0]
                          for name in required_more}
                for name in ('constant0', 'constant1', 'wrapped'):
                    if re.search(TRANSFER, bodies[name]):
                        raise SystemExit(f'{name}: selected helper was not inlined')
                for name, target in [('layer1', 'wrapped'), ('layer2', 'wrapped'), ('general', 'specialize'),
                                     ('ignored0', 'unused'), ('ignored1', 'unused')]:
                    if not re.search(TRANSFER + target + r'\b', bodies[name]):
                        raise SystemExit(f'{name}: helper with no applicable inline budget was copied')
            if filename == 'vir_x86_select.c':
                for name in required_more:
                    body = asm.read_text().split(name + ':\n', 1)[1].split('.Lfunc_end', 1)[0]
                    if 'cmov' not in body:
                        raise SystemExit(f'{name}: missing conditional move')
            if filename == 'vir_x86_dispatch.c':
                body = asm.read_text().split('byte_switch:\n', 1)[1].split('.Lfunc_end', 1)[0]
                if not re.search(r'movzbl\s+[^\n]+, %r10d', body):
                    raise SystemExit('byte_switch: selector was not loaded into dispatch register')
                if re.search(r'mov[lq]\s+%r10d?,', body):
                    raise SystemExit('byte_switch: dead selector was copied or unnecessarily widened')
            if filename == 'vir_x86_ext.c':
                body = asm.read_text().split('mask:\n', 1)[1].split('.Lfunc_end', 1)[0]
                if 'movslq' in body:
                    raise SystemExit('mask: nonnegative masked value was sign-extended')
            if filename == 'vir_x86_blocks.c':
                for name in ('copy24', 'zero24', 'zero_local'):
                    body = asm.read_text().split(name + ':\n', 1)[1].split('.Lfunc_end', 1)[0]
                    if 'rep ' in body or 'movups' not in body:
                        raise SystemExit(f'{name}: missing direct SSE2 block accesses')
                local = asm.read_text().split('zero_local:\n', 1)[1].split('.Lfunc_end', 1)[0]
                if not re.search(r'movups\s+%xmm\d+,\s*[^\n]*\(%r(?:sp|bp)\)', local):
                    raise SystemExit('zero_local: stack displacement missing from vector store')
                local = asm.read_text().split('frame_test:\n', 1)[1].split('.Lfunc_end', 1)[0]
                if not re.search(r'testb\s+\$8,\s*[^\n]*\(%r(?:sp|bp)\)', local):
                    raise SystemExit('frame_test: stack displacement missing from masked test')
                local = asm.read_text().split('frame_words:\n', 1)[1].split('.Lfunc_end', 1)[0]
                if '%rsp' in local or '%rbp' in local:
                    raise SystemExit('frame_words: two-word local still round-trips through the frame')
                body = asm.read_text().split('nonzero:\n', 1)[1].split('.Lfunc_end', 1)[0]
                if 'rep ' in body or re.search(TRANSFER + r'memset', body):
                    raise SystemExit('nonzero: a small constant fill should be stored in place')
                for name in ('copy129', 'zero257', 'dynamic'):
                    body = asm.read_text().split(name + ':\n', 1)[1].split('.Lfunc_end', 1)[0]
                    if 'rep ' not in body and not re.search(TRANSFER + r'mem(?:cpy|set)', body):
                        raise SystemExit(f'{name}: missing generic block-operation fallback')
            if filename == 'vir_x86_cmpmem.c':
                for name, op in [('left', 'cmpq'), ('right', 'cmpq'), ('full32', 'cmpl'), ('sign8', 'cmpb'), ('zero8', 'cmpb'), ('sign16', 'cmpw'), ('indexed', 'cmpq')]:
                    body = asm.read_text().split(name + ':\n', 1)[1].split('.Lfunc_end', 1)[0]
                    if not re.search(op + r'\s+[^\n]*\(%', body):
                        raise SystemExit(f'{name}: missing direct memory comparison')
                for name in ('keep', 'vol', 'narrow'):
                    body = asm.read_text().split(name + ':\n', 1)[1].split('.Lfunc_end', 1)[0]
                    if re.search(r'cmp[bwlq]\s+[^\n]*\(%', body):
                        raise SystemExit(f'{name}: unsafe memory comparison fold')
            if filename == 'vir_x86_testmem.c':
                for name, op in [('flag8', 'testb'), ('flag16', 'testw'), ('flag32', 'testl'), ('flag64', 'testq'), ('branch8', 'testb')]:
                    body = asm.read_text().split(name + ':\n', 1)[1].split('.Lfunc_end', 1)[0]
                    if not re.search(op + r'\s+\$[^,]+,.*\(%', body):
                        raise SystemExit(f'{name}: missing direct memory test')
                body = asm.read_text().split('vol:\n', 1)[1].split('.Lfunc_end', 1)[0]
                if len(re.findall(r'movzbl\s+\(', body)) != 1 or re.search(r'testb\s+\$[^,]+,.*\(%', body):
                    raise SystemExit('vol: volatile load was combined')
            if filename == 'vir_x86_frame.c':
                body = asm.read_text().split('pressure:\n', 1)[1].split('.Lfunc_end', 1)[0]
                if re.search(r'pushq\s+%rbp', body) or not re.search(r'\.cfi_offset\s+%rbp', body):
                    raise SystemExit('pressure: rbp was not allocated with a stack-relative frame')
            if filename == 'vir_x86_bytes.c':
                body = asm.read_text().split('be16:\n', 1)[1].split('.Lfunc_end', 1)[0]
                if 'rorw' not in body or 'movzwl' not in body:
                    raise SystemExit('be16: missing combined word read and byte rotate')
                body = asm.read_text().split('be32:\n', 1)[1].split('.Lfunc_end', 1)[0]
                if 'bswapl' not in body:
                    raise SystemExit('be32: missing combined word read and byte swap')
                body = asm.read_text().split('signed32:\n', 1)[1].split('.Lfunc_end', 1)[0]
                if 'bswapl' not in body or 'movslq' not in body:
                    raise SystemExit('signed32: missing combined signed word read')
                for name in ('signedlow32', 'signedvol32'):
                    body = asm.read_text().split(name + ':\n', 1)[1].split('.Lfunc_end', 1)[0]
                    if 'bswap' in body:
                        raise SystemExit(f'{name}: invalid combined word read')
                for name, opcode in [('be64', 'bswapq'), ('be48', 'bswapl'), ('offset32', 'bswapl')]:
                    body = asm.read_text().split(name + ':\n', 1)[1].split('.Lfunc_end', 1)[0]
                    if opcode not in body:
                        raise SystemExit(f'{name}: missing combined read and byte swap')
                body = asm.read_text().split('bev64:\n', 1)[1].split('.Lfunc_end', 1)[0]
                if body.count('movzbl') != 8 or 'bswap' in body:
                    raise SystemExit('bev64: volatile byte reads were combined')
                for name in ('indexed16', 'indexed32'):
                    body = asm.read_text().split(name + ':\n', 1)[1].split('.Lfunc_end', 1)[0]
                    if not re.search(r'\(%\w+,%\w+,1\)', body):
                        raise SystemExit(f'{name}: missing folded indexed read')
                body = asm.read_text().split('bev16:\n', 1)[1].split('.Lfunc_end', 1)[0]
                if body.count('movzbl') != 2 or 'rorw' in body:
                    raise SystemExit('bev16: volatile byte reads were combined')
            if filename == 'vir_x86_nsw_index.c':
                for name in ('clean16', 'clean8'):
                    body = asm.read_text().split(name + ':\n', 1)[1].split('.Lfunc_end', 1)[0]
                    if 'movslq' in body:
                        raise SystemExit(f'{name}: loaded index was sign-extended again')
                for name, scale in [('be16p', 2), ('be16cast', 2), ('be32cast', 4), ('be64cast', 8), ('load4signed', 4), ('store4signed', 4)]:
                    body = asm.read_text().split(name + ':\n', 1)[1].split('.Lfunc_end', 1)[0]
                    if not re.search(r'\(%\w+,%\w+,' + str(scale) + r'\)', body):
                        raise SystemExit(f'{name}: missing exact scaled address')
                body = asm.read_text().split('rawshift:\n', 1)[1].split('.Lfunc_end', 1)[0]
                if 'shll' not in body:
                    raise SystemExit('rawshift: unproven signed shift was folded')
                body = asm.read_text().split('vol:\n', 1)[1].split('.Lfunc_end', 1)[0]
                if body.count('movzbl') != 2 or 'rorw' in body:
                    raise SystemExit('vol: volatile reads were combined')
            if filename == 'vir_x86_index.c':
                for name, scale in [('load8', 8), ('load4', 4), ('load2', 2), ('load1', 1), ('store8', 8), ('store4', 4), ('cast8', 8), ('cast4', 4), ('cast2', 2), ('caststore4', 4), ('castmod', 8)]:
                    body = asm.read_text().split(name + ':\n', 1)[1].split('.Lfunc_end', 1)[0]
                    if not re.search(r'\(%\w+,%\w+,' + str(scale) + r'\)', body):
                        raise SystemExit(f'{name}: missing indexed memory operand with scale {scale}')
            if filename == 'vir_vector_stride.c':
                loops = set(re.findall(r'vec: (\w+): loop b\d+: vectorized', p.stderr))
                if not required_more <= loops:
                    raise SystemExit(f'{filename}: not vectorized: {required_more-loops}\n{p.stderr}')
            for name, op in packed.items():
                body = asm.read_text().split(name + ':\n', 1)[1].split('.Lfunc_end', 1)[0]
                if op not in body:
                    raise SystemExit(f'{name}: missing packed {op}')
            for obj in (False, True):
                inp = asm
                if obj:
                    inp = d / 'extra.o'
                    run([vpp, *flags, lvl, *aids, '-c', str(extra), '-o', str(inp)], env=testenv)
                exe = d / 'extra'
                run([llvm('clang'), '-no-pie', str(inp), '-o', str(exe)])
                if run([str(exe)]).stdout != extra_expected:
                    raise SystemExit(f'{filename}: output differs')
        if filename == 'vir_x86_nsw_index.c':
            wrapflags = [*flags, '-O2', '-fwrapv', '-DWRAP_MODE']
            run([llvm('clang'), *wrapflags, str(extra), '-no-pie', '-o', str(ref)])
            wrap_expected = run([str(ref)]).stdout
            asm = d / 'wrap.s'
            run([vpp, *wrapflags, '-O3', *aids, '-S', str(extra), '-o', str(asm)], env=env)
            body = asm.read_text().split('be16cast:\n', 1)[1].split('.Lfunc_end', 1)[0]
            if 'shll' not in body:
                raise SystemExit('be16cast: -fwrapv product was moved past sign extension')
            exe = d / 'wrap'
            run([llvm('clang'), '-no-pie', str(asm), '-o', str(exe)])
            if run([str(exe)]).stdout != wrap_expected:
                raise SystemExit('wrapping index differs from clang')
        if filename == 'vir_x86_frame.c':
            asm = d / 'keep-frame.s'
            run([vpp, *flags, '-O3', *aids, '-fno-omit-frame-pointer', '-S', str(extra), '-o', str(asm)], env=env)
            body = asm.read_text().split('pressure:\n', 1)[1].split('.Lfunc_end', 1)[0]
            if not re.search(r'pushq\s+%rbp', body):
                raise SystemExit('pressure: -fno-omit-frame-pointer was ignored')
            exe = d / 'keep-frame'
            run([llvm('clang'), '-no-pie', str(asm), '-o', str(exe)])
            if run([str(exe)]).stdout != extra_expected:
                raise SystemExit('pressure: frame-pointer mode failed')
    # VIR's options must have no effect below -O2.
    for opt in ('-O0', '-O1'):
        outputs = []
        for more in ([], ['-fvir', '-fvectorize', *aids]):
            p = run([vpp, *flags, opt, *more, '-S', str(source), '-o', '-'], env=env)
            outputs.append(p.stdout)
        if outputs[0] != outputs[1]:
            raise SystemExit(f'{opt}: VIR changed assembly')
print('x86 VIR: leaf/call/vector coverage, NaN comparisons, SSE2 multiply/conversions; assembly and own objects run; O0/O1 unchanged')

# The C++ front end's own VIR (-fvir-cxx=only): cxx-run runs these on arm64 only
with tempfile.TemporaryDirectory(prefix='vcc-vir-x86-cxx-') as tmp:
    d = Path(tmp)
    has_avx2 = ' avx2' in open('/proc/cpuinfo').read()
    has_sse42 = ' sse4_2' in open('/proc/cpuinfo').read()
    for name, mode in (('vir-direct-bit-counts', 'only'), ('vir-direct-half-store', 'only'),
                       ('vir-direct-unsigned-to-float', 'only'),
                       ('vir-direct-scalar-semantics', 'only'),
                       ('local-statics', 'only'),
                       ('function-pack-reference-pattern', 'only'),
                       ('ext-vector-bool', 'only'),
                       ('ext.gnu-vector-lax-integer-conversion-overload', 'only'),
                       ('gnu-vector-values', 'only'),
                       ('vir-direct-fallbacks-types', 'only'),
                       ('vir-direct-vector-operators', 'only'),
                       ('vir-direct-vectors', 'only'),
                       ('vir-direct-fallbacks-assign', 'only'),
                       ('trait-of-specialization-naming-its-class', 'only'),
                       ('allocation-default-argument', 'only'),
                       ('allocation-default-placement-delete', 'only'),
                       ('global-allocation-template', 'only'),
                       ('vir-direct-placement-delete', 'only'),
                       ('dcl.attr.grammar-gnu-function-hints', 'only'),
                       ('ext.clang-pragma-attribute-target', 'only'),
                       ('x86-builtin-constexpr-immediate', 'only'),
                       ('x86-header-calls', 'only'),
                       ('x86-sse2-intrinsics', 'only'),
                       ('x86-sse2-ops', 'only'),
                       ('x86-fences', 'only'),
                       ('vir-direct-x86-builtins', 'only'),
                       ('vir-direct-x86-operators', 'only'),
                       ('vir-direct-x86-header-calls', 'only'),
                       ('vir-direct-handlers', 'only'),
                       ('except.throw-unwind', 'only'),
                       ('vir-direct-avx-values', 'only'),
                       ('vir-direct-vector-minmax', 'only'),
                       ('vir-direct-half-union', 'only'),
                       ('vir-direct-always-inline-asm', 'only'),
                       ('vir-direct-ldexp-builtins', 'only'),
                       ('vir-direct-avx-class', 'only'),
                       ('vir-direct-blendvb', 'only'),
                       ('vir-direct-pad-parameter', 'only'),
                       ('vir-direct-member-function-conditional', 'only'),
                       ('vir-direct-unnamed-trivial-abi-parameter', 'only'),
                       ('vir-direct-elementwise-popcount', 'only'),
                       ('vir-direct-named-return-throwing-scope', 'only'),
                       ('vir-direct-by-callee-argument-throws', 'only'),
                       ('vir-direct-reference-init-temporary', 'only'),
                       ('vir-direct-static-unused', 'only'),
                       ('vir-direct-named-return-destructor', 'only'),
                       ('vir-direct-always-inline-trivial-abi', 'only'),
                       ('vir-direct-volatile-wide-assign', 'only'),
                       ('vir-direct-elementwise-sqrt', 'only'),
                       ('vir-direct-long-double-unsigned', 'only'),
                       ('vir-direct-object-size-unknown', 'only'),
                       ('../thread/thread-local-static-member', 'only'),
                       ('../thread/vir-direct-thread-local-reference', 'only'),
                       ('vir-direct-crc32', 'only'),
                       ('vir-direct-cpu-builtins', 'only')):
        source = ROOT / 'src/test/cxx/run' / (name + '.cpp')
        std = []
        if name.startswith('../thread/'):
            std = ['-std=gnu++20']
        for lvl in ('-O0', '-O2'):
            ref, obj, exe = d / 'ref', d / 'cxx.o', d / 'cxx'
            run([llvm('clang++'), *std, lvl, str(source), '-o', str(ref)])
            run([vpp, '-x', 'c++', *std, '--target=x86_64-linux-gnu', lvl, '-fno-pie', f'-fvir-cxx={mode}',
                 '-fvir-verify', '-fvir-check', '-c', str(source), '-o', str(obj)])
            run([llvm('clang++'), '-no-pie', str(obj), '-o', str(exe)])
            # (compiled everywhere; run only where the CPU has what it uses)
            if name in ('vir-direct-avx-values', 'vir-direct-avx-class') and not has_avx2:
                print(f'skip running {name} {lvl}: no AVX2')
                continue
            if name == 'vir-direct-crc32' and not has_sse42:
                print(f'skip running {name} {lvl}: no SSE4.2')
                continue
            if run([str(exe)]).stdout != run([str(ref)]).stdout:
                raise SystemExit(f'{name} {lvl}: output differs from clang++')

# ... its intrinsics as instructions, not asm blocks or lanes, and a static
# helper of them inlined
shape = run([vpp, '-x', 'c++', '--target=x86_64-linux-gnu', '-O2', '-fvir-cxx=only',
             '-S', ROOT / 'src/test/cxx/run/vir-direct-x86-operators.cpp', '-o', '-']).stdout
for instruction in ('punpcklbw', 'pmaxsw', 'pminub', 'paddsb', 'pcmpgtd', 'vpmaddubsw',
                    'vpcmpgtd', 'vpminsw', 'vpmaxub', 'vpaddsw', 'vmovmskps'):
    if not re.search(rf'\b{instruction}\b', shape):
        raise SystemExit(f'vir-direct-x86-operators: no {instruction}')
if re.search(r'\bcall\w*\s.*add_dot', shape):
    raise SystemExit('vir-direct-x86-operators: add_dot not inlined')

# AVX alone has no 256-bit integer instructions
with tempfile.TemporaryDirectory() as scratch:
    source = Path(scratch) / 'avx.cpp'
    source.write_text('typedef int V __attribute__((vector_size(32)));\n'
                      'V sum(V a, V b) { return a + b; }\n')
    out = run([vpp, '-x', 'c++', '--target=x86_64-linux-gnu', '-mavx', '-O2', '-fvir-cxx=only',
               '-S', '-o', '-', str(source)]).stdout
    if 'vpaddd' in out and '%ymm' in out.split('vpaddd', 1)[1].split('\n', 1)[0]:
        raise SystemExit('-mavx: a 256-bit integer instruction')

# without SSE2 a vector is copied byte by byte
with tempfile.TemporaryDirectory() as scratch:
    source = Path(scratch) / 'general.cpp'
    source.write_text('typedef long V __attribute__((vector_size(16)));\n'
                      'void copy(V *to, const V *from) { *to = *from; }\n')
    run([vpp, '-x', 'c++', '--target=x86_64-linux-gnu', '-mgeneral-regs-only', '-O2',
         '-fvir-cxx=only', '-c', '-o', str(Path(scratch) / 'general.o'), str(source)])

# the C++ direct builder (src/test/cxx/vir-direct)
cxx = ROOT / 'src/test/cxx/vir-direct'
direct = [vpp, '-x', 'c++', '-std=c++20', '-w', '-fvir-cxx=only', '-fvir-report',
          '-fvir-verify', '-fvir-check']
x86 = direct + ['--target=x86_64-linux-gnu', '-fno-pie', '-fexceptions',
                '-fno-builtin-memcpy']
with tempfile.TemporaryDirectory(prefix='vcc-vir-cxx-') as tmp:
    for level in ('-O0', '-O2'):
        report = run(x86 + [level, '-c', cxx / 'run.cpp', '-o', f'{tmp}/run.o']).stderr
        if 'not prebuilt' in report or 'prebuilt by the front end' not in report:
            raise SystemExit(f'run.cpp {level}: not all built directly\n{report}')
        run([llvm('clang++'), '-no-pie', '-fno-builtin', f'{tmp}/run.o',
             cxx / 'other.cpp', '-o', f'{tmp}/run'])
        run([f'{tmp}/run'])
    p = subprocess.run(x86 + ['-c', cxx / 'refused.cpp', '-o', f'{tmp}/refused.o'],
                       capture_output=True, text=True, timeout=60)
    # (1: a diagnosed failure; not 0, not a signal)
    if p.returncode != 1 or 'a vector output of asm goto' not in p.stderr:
        raise SystemExit(f'refused.cpp: asm goto vector output not refused\n{p.stderr}')
    p = subprocess.run(x86 + ['-c', cxx / 'polymorphic.cpp', '-o', f'{tmp}/poly.o'],
                       capture_output=True, text=True, timeout=60)
    if p.returncode != 1 or 'trivially copyable' not in p.stderr:
        raise SystemExit(f'polymorphic.cpp: accepted\n{p.stderr}')
    p = subprocess.run(x86 + ['-c', cxx / 'handler-goto.cpp', '-o', f'{tmp}/goto.o'],
                       capture_output=True, text=True, timeout=60)
    if p.returncode != 1 or 'shall not leave or enter' not in p.stderr:
        raise SystemExit(f'handler-goto.cpp: accepted\n{p.stderr}')
    # an instruction only for x86-64 and the header's number of parameters
    run(x86 + ['-c', cxx / 'own-function.cpp', '-o', f'{tmp}/own.o'])
    run(direct + ['--target=aarch64-linux-gnu', '-c', cxx / 'own-function.cpp',
                  '-o', f'{tmp}/own.o'])
    asm = run(direct + ['--target=aarch64-linux-gnu', '-O2', '-S',
                        cxx / 'separator.cpp', '-o', '-']).stdout
    if not re.search(r'\bldrb\b', asm) or not re.search(r'\bstrb\b', asm):
        raise SystemExit(f'separator.cpp: not a byte access\n{asm}')
print('C++ direct builder: ok')

# what the options around a body do to a directly built function
with tempfile.TemporaryDirectory(prefix='vcc-vir-cxx-options-') as tmp:
    source = cxx / 'options.cpp'

    def functions(option, level):
        """the assembly of each function of options.cpp"""
        asm = run(x86 + [option, level, '-S', source, '-o', '-']).stdout
        return {m[1]: m[0] for m in
                re.finditer(r'^(\w+):.*?\.cfi_endproc', asm, re.M | re.S)}

    for level in ('-O0', '-O2'):
        got = functions('-fstack-protector-strong', level)
        guarded = {n for n in ('scalar', 'array', 'address')
                   if '__stack_chk_fail' in got[n]}
        if '__stack_chk_fail' in got['unguarded']:
            raise SystemExit(f'no_stack_protector {level}: guarded')
        if guarded != {'array', 'address'}:
            raise SystemExit(f'-fstack-protector-strong {level}: guards {guarded}')
        if '__stack_chk_fail' not in functions('-fstack-protector-all', level)['scalar']:
            raise SystemExit(f'-fstack-protector-all {level}: scalar unguarded')
        if 'endbr64' not in functions('-fcf-protection=branch', level)['scalar']:
            raise SystemExit(f'-fcf-protection=branch {level}: no endbr64')
        if functions('-fpatchable-function-entry=3', level)['scalar'].count('\tnop\n') < 3:
            raise SystemExit(f'-fpatchable-function-entry {level}: no nops')
        got = functions('-finstrument-functions', level)
        if (got['scalar'].count('__cyg_profile_func_enter') != 1 or
                '__cyg_profile_func_exit' not in got['scalar'] or
                '__cyg_profile' in got['unhooked']):
            raise SystemExit(f'-finstrument-functions {level}: hooks')
        left = functions('-ftrivial-auto-var-init=zero', level)['left']
        if re.search(r'xmm|\$0|memset|rep', left):
            raise SystemExit(f'uninitialized {level}: zeroed\n{left}')
        run(x86 + ['-ftrivial-auto-var-init=zero', level, '-c', source,
                   '-o', f'{tmp}/o.o'])
        run([llvm('clang++'), '-no-pie', f'{tmp}/o.o', '-o', f'{tmp}/o'])
        out = run([f'{tmp}/o']).stdout
        if out != '2 2 3 1\n':
            raise SystemExit(f'-ftrivial-auto-var-init=zero {level}: {out}')
print('C++ direct builder options: ok')

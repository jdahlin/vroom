#!/usr/bin/env python3
"""Check register/effect contracts used by machine-Record optimizations.

This host-only test needs a C compiler and the checkout, no target toolchain.
Use --sanitize to run the same contract checks with ASan and UBSan.
"""
import argparse
from pathlib import Path
import subprocess
import tempfile

from hostenv import R, llvm

SOURCE = r'''
#include <assert.h>
#include "arch/x64/codegen/effects.cpp"
#include "arch/x64/codegen/extensions.cpp"

static Record instruction(int op, int size)
{
    return (Record){ .opcode = op, .size = size,
                  .registers = { Rax, Rcx, Rdx, X64RegisterNone } };
}
static int has(RecordRegisterMask value, int reg) { return (value & (UINT64_C(1) << reg)) != 0; }
int main(void)
{
    /* Every existing opcode needs metadata; new unknown records are opaque. */
    for (int op = 0; op < X64OpCount; op++) {
        Record i = instruction(op, 8);
        RecordEffects f = x64_record_effects(NULL, &i);
        assert(op == X64OpRaw || f.defines != X64_ALL_REGISTERS || f.used != X64_ALL_REGISTERS);
        if (f.flags & RecordEffectPure)
            assert(!(f.flags & (RecordEffectLoad | RecordEffectStore | RecordEffectTrap | RecordEffectFloat | RecordEffectBarrier)));
    }
    Record i = instruction(X64OpCount, 8);
    RecordEffects f = x64_record_effects(NULL, &i);
    assert(f.defines == X64_ALL_REGISTERS && f.used == X64_ALL_REGISTERS);
    assert((f.flags & RecordEffectBarrier) && !(f.flags & RecordEffectPure));

    /* Scaled LEA is integer address arithmetic, with two explicit sources
       and no flags, memory or implicit register effects. */
    for (int size=4;size<=8;size+=4) {
        i = instruction(X64OpLeascale,size); i.shift=3;
        f = x64_record_effects(NULL,&i);
        assert(f.defines == X64_REGISTER_BIT(Rax) && f.used == (X64_REGISTER_BIT(Rcx)|X64_REGISTER_BIT(Rdx)));
        assert(f.flags == RecordEffectPure && f.branch == RecordBranchNone);
        assert(x64_flow_table()[X64OpLeascale] == RecordFlowNext);
    }

    /* Legacy scalar square root retains the destination's upper SIMD lanes
       and can raise an FP exception; it neither branches nor changes flags. */
    for (int size = 4; size <= 8; size += 4) {
        i = (Record){ .opcode=X64OpFsqrt, .size=size, .registers={Xmm8,(Xmm0 + 1),X64RegisterNone,X64RegisterNone} };
        f = x64_record_effects(NULL, &i);
        assert(has(f.defines,Xmm8) && has(f.used,Xmm8) && has(f.used,(Xmm0 + 1)));
        assert((f.flags & (RecordEffectFloat|RecordEffectTrap)) == (RecordEffectFloat|RecordEffectTrap));
        assert(!(f.flags & (RecordEffectPure|RecordEffectWritesFlags)) && f.branch == RecordBranchNone);
        assert(x64_flow_table()[X64OpFsqrt] == RecordFlowNext);
    }

    /* SSE4's fixed operands/results are not explicit Record registers. */
    i = instruction(X64OpBlendvb, 16);
    f = x64_record_effects(NULL, &i);
    assert(f.defines == X64_REGISTER_BIT(Xmm0 + 1));
    assert(f.used == (X64_REGISTER_BIT(Xmm0) | X64_REGISTER_BIT(Xmm0 + 1) | X64_REGISTER_BIT(Xmm0 + 2)));
    assert(f.flags == RecordEffectPure && f.branch == RecordBranchNone);
    assert(x64_flow_table()[X64OpBlendvb] == RecordFlowNext);
    for (unsigned kind = 0; kind < 4; kind++) {
        i = instruction(X64OpPcmpstr, 16); i.condition = kind;
        f = x64_record_effects(NULL, &i);
        assert(f.defines == X64_REGISTER_BIT((kind & 1) ? Rcx : Xmm0));
        assert(f.used == (X64_REGISTER_BIT(Xmm0) | X64_REGISTER_BIT(Xmm0 + 1) |
                        ((kind & 2) ? 0 : X64_REGISTER_BIT(Rax) | X64_REGISTER_BIT(Rdx))));
        assert((f.flags & RecordEffectWritesFlags) && !(f.flags & (RecordEffectReadsFlags | RecordEffectFloat)));
        assert(f.branch == RecordBranchNone && x64_flow_table()[X64OpPcmpstr] == RecordFlowNext);
    }
    /* A local width proof must not cross labels or mistake a zero-count
       shift/partial/signed write for a full unsigned result. */
    X64LoweringContext state = { .record_count=1, .records=&i };
    CodegenContext context = { .x64_context=&state };
    i = instruction(X64OpLd,4);
    assert(x64_last_u32(&context,Rax));
    assert(!x64_last_u32(&context,Rcx));
    i.condition=1; assert(!x64_last_u32(&context,Rax));
    i = instruction(X64OpMov,1); assert(!x64_last_u32(&context,Rax));
    i.size=4; assert(x64_last_u32(&context,Rax));
    i = instruction(X64OpAddi,4); assert(x64_last_u32(&context,Rax));
    i = instruction(X64OpLeascale,4); assert(x64_last_u32(&context,Rax));
    i.size=8; assert(!x64_last_u32(&context,Rax));
    i = instruction(X64OpShli,4); i.immediate=0; assert(!x64_last_u32(&context,Rax));
    i = instruction(X64OpBsf,4); assert(!x64_last_u32(&context,Rax));
    i = instruction(X64OpLabel,4); assert(!x64_last_u32(&context,Rax));
    i = instruction(X64OpMovi,8); i.immediate=UINT32_MAX; assert(x64_last_u32(&context,Rax));
    i.immediate=-1; assert(!x64_last_u32(&context,Rax));
    state.record_count=0; assert(!x64_last_u32(&context,Rax));

    /* Whole-register liveness must retain high bits of partial GPR writes. */
    i = instruction(X64OpMov, 1);
    f = x64_record_effects(NULL, &i);
    assert(has(f.defines, Rax) && has(f.used, Rax) && has(f.used, Rcx));
    i.size = 4;
    f = x64_record_effects(NULL, &i);
    assert(has(f.defines, Rax) && !has(f.used, Rax));
    i = instruction(X64OpSetcc, 4);
    f = x64_record_effects(NULL, &i);
    assert(has(f.defines, Rax) && !has(f.used, Rax) && (f.flags & RecordEffectReadsFlags));

    /* These printer expansions have hidden scratch registers and state. */
    i = instruction(X64OpFsetcc, 4);
    f = x64_record_effects(NULL, &i);
    assert(has(f.defines, R11) && has(f.used, R11));
    assert((f.flags & (RecordEffectReadsFlags | RecordEffectWritesFlags)) == (RecordEffectReadsFlags | RecordEffectWritesFlags));
    i = instruction(X64OpDiv, 8);
    f = x64_record_effects(NULL, &i);
    assert(has(f.used, Rax) && has(f.used, Rdx));
    assert(has(f.defines, Rax) && has(f.defines, Rdx) && (f.flags & RecordEffectTrap));
    i = instruction(X64OpShl, 8);
    f = x64_record_effects(NULL, &i);
    assert(has(f.used, Rcx) && (f.flags & RecordEffectReadsFlags)); /* count may be zero */
    i = instruction(X64OpRep, 1);
    f = x64_record_effects(NULL, &i);
    assert(has(f.used, Rsi) && has(f.defines, Rsi) && has(f.defines, Rdi) && has(f.defines, Rcx));
    assert(f.flags & RecordEffectReadsFlags); /* direction flag */
    i.condition = 1;
    f = x64_record_effects(NULL, &i);
    assert(has(f.used, Rax) && !has(f.defines, Rax) && !has(f.defines, Rsi));

    /* TLS local-exec preserves flags; initial-exec adds; dynamic calls. */
    i = instruction(X64OpTls, 8);
    f = x64_record_effects(NULL, &i);
    assert(!(f.flags & (RecordEffectWritesFlags | RecordEffectCall)));
    i.condition = 1;
    f = x64_record_effects(NULL, &i);
    assert((f.flags & RecordEffectWritesFlags) && !(f.flags & RecordEffectCall));
    i.condition = 2;
    f = x64_record_effects(NULL, &i);
    assert((f.flags & RecordEffectCall) && has(f.defines, R11) && has(f.defines, Xmm15));
    assert(has(f.used, Rsp) && !has(f.used, Rdi)); /* descriptor replaces Rdi */

    /* Aligned local slots use R12 even when the Record names Rbp. */
    WalkState wk = { .frame_alignment = 32 };
    CodegenContext e = { .walk_state = &wk };
    i = instruction(X64OpLd, 8);
    i.registers[1] = Rbp; i.offset = -16;
    f = x64_record_effects(&e, &i);
    assert(has(f.used, R12) && !(f.flags & RecordEffectPure));
    wk.frame_alignment = 16;
    assert(!has(x64_record_effects(&e, &i).used, R12));

    /* Nonlocal resume reconstructs an aligned base before private loads. */
    i = instruction(X64OpResumeFrame, 8);
    f = x64_record_effects(&e, &i);
    assert(!f.defines && !f.used && !(f.flags & RecordEffectWritesFlags)); /* standard frame: no-op */
    wk.frame_alignment = 64;
    f = x64_record_effects(&e, &i);
    assert(has(f.defines, R12) && has(f.used, Rbp));
    assert((f.flags & RecordEffectBarrier) && (f.flags & RecordEffectWritesFlags));

    /* Scalar SSE preserves destination lanes and observes FP environment. */
    const int fp[] = { X64OpFadd, X64OpFdiv, X64OpCvti2f, X64OpCvtf2f };
    for (unsigned k = 0; k < sizeof(fp) / sizeof(fp[0]); k++) {
        i = instruction(fp[k], 4); i.registers[0] = Xmm8; i.registers[1] = Xmm0;
        f = x64_record_effects(NULL, &i);
        assert(has(f.used, Xmm8) && has(f.defines, Xmm8));
        assert((f.flags & RecordEffectFloat) && !(f.flags & RecordEffectPure));
    }
    i = instruction(X64OpX87, 10); i.condition = X64X87Ucomip;
    f = x64_record_effects(NULL, &i);
    assert((f.flags & RecordEffectBarrier) && (f.flags & RecordEffectWritesFlags));
    i = instruction(X64OpRaw, 8);
    f = x64_record_effects(NULL, &i);
    assert(f.defines == X64_ALL_REGISTERS && f.used == X64_ALL_REGISTERS && f.branch == RecordBranchIndirect);
    return 0;
}
'''


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--cc', default=llvm('clang'))
    parser.add_argument('--sanitize', action='store_true')
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix='vcc-rec-effects-') as tmp:
        source = Path(tmp) / 'effects.c'
        binary = Path(tmp) / 'effects'
        source.write_text(SOURCE)
        flags = ['-fsanitize=address,undefined', '-fno-omit-frame-pointer'] if args.sanitize else []
        subprocess.run([args.cc, '-x', 'c++', '-std=gnu++23', '-Wno-c++11-narrowing', '-O1', '-g', '-I', str(Path(R) / 'src'), '-I', str(Path(R) / 'src' / 'include'), '-I', str(Path(R) / 'src' / 'include' / 'host-posix'),
                        *flags, str(source), '-o', str(binary)], check=True, timeout=30)
        subprocess.run([str(binary)], check=True, timeout=10)
    print('machine record effect contracts: PASS')


if __name__ == '__main__':
    main()

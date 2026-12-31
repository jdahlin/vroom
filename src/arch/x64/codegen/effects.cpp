/* Physical-register and observable effects of x86 records. Keep this alongside
 * the printer: several records expand into multiple machine instructions.
 */
module;

#include <stdint.h>
#include "common/literal.h"

module codegen;

import :internal;
import :x64;

extern "C++" {

namespace codegen
{

#define X64_REGISTER_BIT(r) (UINT64_C(1) << (r))
#define X64_GENERAL_ARGUMENT_REGISTERS                                         \
    (X64_REGISTER_BIT(Rdi) | X64_REGISTER_BIT(Rsi) | X64_REGISTER_BIT(Rdx) |   \
     X64_REGISTER_BIT(Rcx) | X64_REGISTER_BIT(R8) | X64_REGISTER_BIT(R9))
#define X64_FLOAT_ARGUMENT_REGISTERS (UINT64_C(0xff) << Xmm0)
#define X64_CALL_DEFINED_REGISTERS                                             \
    (X64_TEMPORARIES | X64_REGISTER_BIT(R11) | (UINT64_C(0xffff) << Xmm0))
#define X64_CALL_USED_REGISTERS                                                \
    (X64_GENERAL_ARGUMENT_REGISTERS | X64_FLOAT_ARGUMENT_REGISTERS |           \
     X64_REGISTER_BIT(Rax) | X64_REGISTER_BIT(R10) | X64_REGISTER_BIT(Rsp))
#define X64_ALL_REGISTERS ((UINT64_C(1) << (Xmm15 + 1)) - 1)
#define X_D RecordOperandDefines0
#define X_U RecordOperandUses1
#define X_V RecordOperandUses2
#define X_P RecordEffectPure
#define X_W RecordEffectWritesFlags
#define X_R RecordEffectReadsFlags
#define X_MEM (RecordEffectLoad | RecordEffectStore | RecordEffectTrap)
#define X_CALL_FLAGS                                                           \
    (X_MEM | RecordEffectCall | X_W | RecordEffectFloat | RecordEffectBarrier)
#define X_DESC(regs_, flags_) {.registers = (regs_), .flags = (flags_)}

// NOLINTNEXTLINE(modernize-avoid-c-arrays): a table indexed by its designators
static constexpr auto x64_op_descriptors = common::indexed_table<
    RecordOpDescriptor, X64OpCount>(
    {{X64OpCmov, X_DESC(X_D | X_U | X_V, X_P | X_R)},
     {X64OpCmpm, X_DESC(X_U | X_V | RecordOperandUses3,
                        RecordEffectLoad | RecordEffectTrap | X_W)},
     {X64OpTestm, X_DESC(X_U | RecordOperandUses3,
                         RecordEffectLoad | RecordEffectTrap | X_W)},
     {X64OpAlum, X_DESC(X_D | X_U | X_V | RecordOperandUses3,
                        RecordEffectLoad | RecordEffectTrap | X_W)},
     {X64OpRmw,
      X_DESC(X_U | X_V | RecordOperandUses3,
             RecordEffectLoad | RecordEffectStore | RecordEffectTrap | X_W)},
     {X64OpLdx, X_DESC(X_D | X_U | RecordOperandUses3,
                       RecordEffectLoad | RecordEffectTrap)},
     {X64OpStx, X_DESC(X_U | X_V | RecordOperandUses3,
                       RecordEffectStore | RecordEffectTrap)},
     {X64OpLabel, X_DESC(0, RecordEffectLabel)},
     {X64OpMov, X_DESC(X_D | X_U, X_P)},
     {X64OpMovi, X_DESC(X_D, X_P)},
     {X64OpFld, X_DESC(X_D, X_P)},
     {X64OpLd, X_DESC(X_D | X_U, RecordEffectLoad | RecordEffectTrap)},
     {X64OpSt, X_DESC(X_U | X_V, RecordEffectStore | RecordEffectTrap)},
     {X64OpSti, X_DESC(X_U, RecordEffectStore | RecordEffectTrap)},
     {X64OpStxi,
      X_DESC(X_U | RecordOperandUses3, RecordEffectStore | RecordEffectTrap)},
     {X64OpLea, X_DESC(X_D | X_U, X_P)},
     {X64OpLeascale, X_DESC(X_D | X_U | X_V, X_P)},
     {X64OpAdd, X_DESC(X_D | X_U | X_V, X_P | X_W)},
     {X64OpSub, X_DESC(X_D | X_U | X_V, X_P | X_W)},
     {X64OpAnd, X_DESC(X_D | X_U | X_V, X_P | X_W)},
     {X64OpOr, X_DESC(X_D | X_U | X_V, X_P | X_W)},
     {X64OpXor, X_DESC(X_D | X_U | X_V, X_P | X_W)},
     {X64OpImul, X_DESC(X_D | X_U | X_V, X_P | X_W)},
     {X64OpAdc, X_DESC(X_D | X_U | X_V, X_P | X_R | X_W)},
     {X64OpSbb, X_DESC(X_D | X_U | X_V, X_P | X_R | X_W)},
     {X64OpAddi, X_DESC(X_D | X_U, X_P | X_W)},
     {X64OpSubi, X_DESC(X_D | X_U, X_P | X_W)},
     {X64OpAndi, X_DESC(X_D | X_U, X_P | X_W)},
     {X64OpOri, X_DESC(X_D | X_U, X_P | X_W)},
     {X64OpXori, X_DESC(X_D | X_U, X_P | X_W)},
     {X64OpImuli, X_DESC(X_D | X_U, X_P | X_W)},
     /* A zero (possibly variable) shift count preserves flags: x64_record_effects. */
     {X64OpShli, X_DESC(X_D | X_U, X_P | X_R | X_W)},
     {X64OpShri, X_DESC(X_D | X_U, X_P | X_R | X_W)},
     {X64OpSari, X_DESC(X_D | X_U, X_P | X_R | X_W)},
     /* (a rotate keeps ZF, SF and PF) */
     {X64OpRoli, X_DESC(X_D | X_U, X_P | X_R | X_W)},
     {X64OpShl,
      {.registers = X_D | X_U | X_V,
       .flags = X_P | X_R | X_W,
       .implicit_used = X64_REGISTER_BIT(Rcx)}},
     {X64OpShr,
      {.registers = X_D | X_U | X_V,
       .flags = X_P | X_R | X_W,
       .implicit_used = X64_REGISTER_BIT(Rcx)}},
     {X64OpSar,
      {.registers = X_D | X_U | X_V,
       .flags = X_P | X_R | X_W,
       .implicit_used = X64_REGISTER_BIT(Rcx)}},
     {X64OpNeg, X_DESC(X_D | X_U, X_P | X_W)},
     {X64OpNot, X_DESC(X_D | X_U, X_P)},
     {X64OpCmp, X_DESC(X_U | X_V, X_P | X_W)},
     {X64OpCmpi, X_DESC(X_U, X_P | X_W)},
     {X64OpBt, X_DESC(X_U, X_P | X_W)},
     {X64OpTest, X_DESC(X_U, X_P | X_W)},
     {X64OpTestr, X_DESC(X_U | X_V, X_P | X_W)},
     {X64OpTesti, X_DESC(X_U, X_P | X_W)},
     {X64OpSetcc, X_DESC(X_D, X_P | X_R)},
     {X64OpJmp, {.branch = RecordBranchJump}},
     {X64OpJcc, {.branch = RecordBranchConditional, .flags = X_R}},
     {X64OpCall,
      {.flags = X_CALL_FLAGS,
       .implicit_defined = X64_CALL_DEFINED_REGISTERS,
       .implicit_used = X64_CALL_USED_REGISTERS}},
     {X64OpCallr,
      {.registers = X_U,
       .flags = X_CALL_FLAGS,
       .implicit_defined = X64_CALL_DEFINED_REGISTERS,
       .implicit_used = X64_CALL_USED_REGISTERS}},
     {X64OpCallm,
      {.registers = X_U | RecordOperandUses3,
       .flags = X_CALL_FLAGS,
       .implicit_defined = X64_CALL_DEFINED_REGISTERS,
       .implicit_used = X64_CALL_USED_REGISTERS}},
     {X64OpTail,
      {.branch = RecordBranchReturn,
       .flags = RecordEffectBarrier,
       .implicit_used = X64_GENERAL_ARGUMENT_REGISTERS}},
     {X64OpTailcall,
      {.registers = X_U | RecordOperandUses3,
       .branch = RecordBranchReturn,
       .flags = X_MEM | RecordEffectFloat | RecordEffectBarrier,
       .implicit_used = X64_CALL_USED_REGISTERS}},
     {X64OpReturn,
      {.branch = RecordBranchReturn,
       .flags = X_MEM | RecordEffectBarrier,
       .implicit_used = X64_REGISTER_BIT(Rax) | X64_REGISTER_BIT(Rdx) |
                        X64_REGISTER_BIT(Xmm0) | X64_REGISTER_BIT(Xmm0 + 1)}},
     {X64OpPush,
      {.registers = X_U,
       .flags = RecordEffectStore | RecordEffectTrap,
       .implicit_defined = X64_REGISTER_BIT(Rsp),
       .implicit_used = X64_REGISTER_BIT(Rsp)}},
     {X64OpPop,
      {.registers = X_D,
       .flags = RecordEffectLoad | RecordEffectTrap,
       .implicit_defined = X64_REGISTER_BIT(Rsp),
       .implicit_used = X64_REGISTER_BIT(Rsp)}},
     {X64OpAdjsp,
      {.flags = X_P | X_W,
       .implicit_defined = X64_REGISTER_BIT(Rsp),
       .implicit_used = X64_REGISTER_BIT(Rsp)}},
     {X64OpCqo,
      {.flags = X_P,
       .implicit_defined = X64_REGISTER_BIT(Rdx),
       .implicit_used = X64_REGISTER_BIT(Rax)}},
     {X64OpIdiv,
      {.registers = X_U,
       .flags = RecordEffectTrap | X_W,
       .implicit_defined = X64_REGISTER_BIT(Rax) | X64_REGISTER_BIT(Rdx),
       .implicit_used = X64_REGISTER_BIT(Rax) | X64_REGISTER_BIT(Rdx)}},
     {X64OpDiv,
      {.registers = X_U,
       .flags = RecordEffectTrap | X_W,
       .implicit_defined = X64_REGISTER_BIT(Rax) | X64_REGISTER_BIT(Rdx),
       .implicit_used = X64_REGISTER_BIT(Rax) | X64_REGISTER_BIT(Rdx)}},
     {X64OpMulw,
      {.registers = X_U,
       .flags = X_P | X_W,
       .implicit_defined = X64_REGISTER_BIT(Rax) | X64_REGISTER_BIT(Rdx),
       .implicit_used = X64_REGISTER_BIT(Rax)}},
     {X64OpSmulw,
      {.registers = X_U,
       .flags = X_P | X_W,
       .implicit_defined = X64_REGISTER_BIT(Rax) | X64_REGISTER_BIT(Rdx),
       .implicit_used = X64_REGISTER_BIT(Rax)}},
     {X64OpUd2, X_DESC(0, RecordEffectTrap | RecordEffectBarrier)},
     {X64OpTls, X_DESC(X_D, RecordEffectLoad | RecordEffectTrap)},
     /* dynamic model below */
     {X64OpGot, X_DESC(X_D, RecordEffectLoad | RecordEffectTrap)},
     {X64OpXchg,
      X_DESC(X_D | RecordOperandUses0 | X_U, X_MEM | RecordEffectBarrier)},
     {X64OpXadd, X_DESC(X_D | RecordOperandUses0 | X_U,
                        X_MEM | RecordEffectBarrier | X_W)},
     {X64OpCmpxchg,
      {.registers = X_U | X_V,
       .flags = X_MEM | RecordEffectBarrier | X_W,
       .implicit_defined = X64_REGISTER_BIT(Rax),
       .implicit_used = X64_REGISTER_BIT(Rax)}},
     {X64OpMfence, X_DESC(0, RecordEffectBarrier)},
     {X64OpBlendvb,
      {.flags = X_P,
       .implicit_defined = X64_REGISTER_BIT(Xmm0 + 1),
       .implicit_used = X64_REGISTER_BIT(Xmm0) | X64_REGISTER_BIT(Xmm0 + 1) |
                        X64_REGISTER_BIT(Xmm0 + 2)}},
     {X64OpPcmpstr,
      {.flags = X_P | X_W,
       .implicit_used = X64_REGISTER_BIT(Xmm0) | X64_REGISTER_BIT(Xmm0 + 1)}},
     {X64OpRaw,
      {.branch = RecordBranchIndirect,
       .flags = X_MEM | RecordEffectBarrier | X_R | X_W | RecordEffectFloat,
       .implicit_defined = X64_ALL_REGISTERS,
       .implicit_used = X64_ALL_REGISTERS}},
     {X64OpBarrier, X_DESC(0, RecordEffectLoad | RecordEffectStore |
                                  RecordEffectBarrier | X_R | X_W)},
     {X64OpPrologue, X_DESC(0, RecordEffectLoad | RecordEffectStore |
                                   RecordEffectBarrier | X_R | X_W)},
     {X64OpFrameless, X_DESC(0, RecordEffectLoad | RecordEffectStore |
                                    RecordEffectBarrier | X_R | X_W)},
     {X64OpLeal, X_DESC(X_D, X_P)},
     {X64OpJmpr, {.registers = X_U, .branch = RecordBranchIndirect}},
     {X64OpJmpm,
      {.registers = X_U | RecordOperandUses3,
       .branch = RecordBranchIndirect,
       .flags = RecordEffectLoad}},
     {X64OpJte, X_DESC(0, RecordEffectBarrier)},
     {X64OpNamed, X_DESC(0, RecordEffectLabel | RecordEffectBarrier)},
     {X64OpEhmark, X_DESC(0, RecordEffectLabel | RecordEffectBarrier)},
     /* Undefined destination for zero input is conservatively an old value. */
     {X64OpBsf, X_DESC(X_D | RecordOperandUses0 | X_U, X_P | X_W)},
     {X64OpPopcnt, X_DESC(X_D | X_U, X_P | X_W)},
     {X64OpTzcnt, X_DESC(X_D | X_U, X_P | X_W)},
     {X64OpLzcnt, X_DESC(X_D | X_U, X_P | X_W)},
     {X64OpBlsr, X_DESC(X_D | X_U, X_P | X_W)},
     {X64OpBlsi, X_DESC(X_D | X_U, X_P | X_W)},
     {X64OpBlsmsk, X_DESC(X_D | X_U, X_P | X_W)},
     {X64OpAndn, X_DESC(X_D | X_U | X_V, X_P | X_W)},
     {X64OpBsr, X_DESC(X_D | RecordOperandUses0 | X_U, X_P | X_W)},
     {X64OpBswap, X_DESC(X_D | RecordOperandUses0 | X_U, X_P)},
     {X64OpCrc32, X_DESC(X_D | X_U | X_V, X_P)},
     {X64OpExt, X_DESC(X_D | X_U, X_P)},
     /* Direction flag is an input even though REP leaves arithmetic flags alone. */
     {X64OpRep,
      {.flags = X_MEM | RecordEffectBarrier | X_R,
       .implicit_defined = X64_REGISTER_BIT(Rcx) | X64_REGISTER_BIT(Rdi),
       .implicit_used = X64_REGISTER_BIT(Rcx) | X64_REGISTER_BIT(Rdi)}},
     {X64OpFadd, X_DESC(X_D | RecordOperandUses0 | X_U | X_V,
                        RecordEffectFloat | RecordEffectTrap)},
     {X64OpFsub, X_DESC(X_D | RecordOperandUses0 | X_U | X_V,
                        RecordEffectFloat | RecordEffectTrap)},
     {X64OpFmul, X_DESC(X_D | RecordOperandUses0 | X_U | X_V,
                        RecordEffectFloat | RecordEffectTrap)},
     {X64OpFdiv, X_DESC(X_D | RecordOperandUses0 | X_U | X_V,
                        RecordEffectFloat | RecordEffectTrap)},
     {X64OpFxor, X_DESC(X_D | X_U | X_V, X_P)},
     {X64OpFequal, X_DESC(X_D | RecordOperandUses0 | X_U | X_V,
                          RecordEffectFloat | RecordEffectTrap)},
     {X64OpFsqrt, X_DESC(X_D | RecordOperandUses0 | X_U,
                         RecordEffectFloat | RecordEffectTrap)},
     {X64OpFcmp, X_DESC(X_U | X_V, RecordEffectFloat | RecordEffectTrap | X_W)},
     {X64OpFsetcc,
      {.registers = X_D,
       .flags = X_P | X_R | X_W,
       .implicit_defined = X64_REGISTER_BIT(R11),
       .implicit_used = X64_REGISTER_BIT(R11)}},
     {X64OpCvti2f, X_DESC(X_D | RecordOperandUses0 | X_U,
                          RecordEffectFloat | RecordEffectTrap)},
     {X64OpCvtf2i, X_DESC(X_D | X_U, RecordEffectFloat | RecordEffectTrap)},
     {X64OpCvtf2f, X_DESC(X_D | RecordOperandUses0 | X_U,
                          RecordEffectFloat | RecordEffectTrap)},
     /* x87 stack and control/status state are not physical GPR/XMM bits. */
     {X64OpX87,
      X_DESC(X_U, RecordEffectFloat | RecordEffectTrap | RecordEffectBarrier)},
     {X64OpResumeFrame,
      {.flags = RecordEffectBarrier | X_W,
       .implicit_defined = X64_REGISTER_BIT(R12),
       .implicit_used = X64_REGISTER_BIT(Rbp)}},
     {X64OpProbe,
      {.flags = RecordEffectLoad | RecordEffectStore | RecordEffectTrap |
                RecordEffectBarrier | X_W,
       .implicit_used = X64_REGISTER_BIT(Rax) | X64_REGISTER_BIT(Rsp)}},
     {X64OpFrameaddr,
      {.registers = X_D,
       .flags = X_P,
       .implicit_used = X64_REGISTER_BIT(Rbp)}}});

static RecordRegisterMask x64_effect_register_mask(unsigned r)
{
    if (r == X64RegisterFrame)
        return X64_REGISTER_BIT(Rsp);
    if (r <= Xmm15) {
        return X64_REGISTER_BIT(r);
    }
    return 0;
    /* RIP is not a mutable register. */
}

RecordEffects x64_record_effects(const CodegenContext *e, const Record *i)
{
    if (i->opcode >= X64OpCount)
        return VCC_LITERAL(RecordEffects, .defines = X64_ALL_REGISTERS,
                           .used = X64_ALL_REGISTERS,
                           .flags = X_MEM | RecordEffectFloat |
                                    RecordEffectBarrier | X_R | X_W,
                           .branch = RecordBranchIndirect);
    const RecordOpDescriptor *d = &x64_op_descriptors[i->opcode];
    /* A newly added opcode without metadata must be opaque, never a no-op. */
    if (!d->registers && !d->branch && !d->flags && !d->implicit_defined &&
        !d->implicit_used)
        return VCC_LITERAL(RecordEffects, .defines = X64_ALL_REGISTERS,
                           .used = X64_ALL_REGISTERS,
                           .flags = X_MEM | RecordEffectFloat |
                                    RecordEffectBarrier | X_R | X_W,
                           .branch = RecordBranchIndirect);
    RecordEffects f = {.defines = d->implicit_defined,
                       .used = d->implicit_used,
                       .flags = d->flags,
                       .branch = d->branch};
    if (i->opcode == X64OpBswap && i->size == 2)
        f.flags |= RecordEffectWritesFlags; /* byte rotate */
    if (d->registers & RecordOperandDefines0)
        f.defines |= x64_effect_register_mask(i->registers[0]);
    if (d->registers & RecordOperandUses0)
        f.used |= x64_effect_register_mask(i->registers[0]);
    if (d->registers & RecordOperandUses1)
        f.used |= x64_effect_register_mask(i->registers[1]);
    if (d->registers & RecordOperandUses2)
        f.used |= x64_effect_register_mask(i->registers[2]);
    if (d->registers & RecordOperandUses3)
        f.used |= x64_effect_register_mask(i->registers[3]);
    /* an SSE op on memory (addsd -8(%rbp), %xmm0: copies.cpp's fold) writes no integer flag
       and is floating point, unlike the integer ALU ops X64OpAlum otherwise holds */
    if (i->opcode == X64OpAlum && i->condition >= X64OpFadd &&
        i->condition <= X64OpFdiv) {
        f.flags &= static_cast<uint16_t>(~RecordEffectWritesFlags);
        f.flags |= RecordEffectFloat;
    }

    if (i->opcode == X64OpAlum &&
        (i->condition == X64OpAdc || i->condition == X64OpSbb))
        f.flags |= RecordEffectReadsFlags;

    if ((i->opcode == X64OpShli || i->opcode == X64OpShri ||
         i->opcode == X64OpSari || i->opcode == X64OpRoli) &&
        (i->immediate & 31))
        f.flags &= static_cast<uint16_t>(~RecordEffectReadsFlags);

    /* Only MOV and narrow ALU/atomic operations can leave GPR high bits.
	 * SETCC and EXT contain a widening move; LD also always widens GPRs.
	 */
    if ((d->registers & RecordOperandDefines0) && i->size < 4 &&
        i->registers[0] < Xmm0 && i->opcode != X64OpLd &&
        i->opcode != X64OpLdx && i->opcode != X64OpExt &&
        i->opcode != X64OpSetcc && i->opcode != X64OpFsetcc)
        f.used |= x64_effect_register_mask(i->registers[0]);
    /* (the byte joins the zero in front of the compare) */
    if (i->opcode == X64OpSetcc && i->shift == X64SetccZeroed)
        f.used |= x64_effect_register_mask(i->registers[0]);
    if ((i->opcode == X64OpLd || i->opcode == X64OpSt ||
         i->opcode == X64OpSti || i->opcode == X64OpLdx ||
         i->opcode == X64OpStx || i->opcode == X64OpStxi ||
         i->opcode == X64OpTestm || i->opcode == X64OpCmpm ||
         i->opcode == X64OpRmw || i->opcode == X64OpAlum ||
         i->opcode == X64OpCallm || i->opcode == X64OpJmpm ||
         i->opcode == X64OpLea || i->opcode == X64OpXchg ||
         i->opcode == X64OpXadd || i->opcode == X64OpCmpxchg ||
         i->opcode == X64OpX87) &&
        i->registers[1] == Rbp && i->offset < 0 &&
        (!e || e->walk_state->frame_alignment > 16))
        f.used |=
            X64_REGISTER_BIT(R12); /* printer's realigned local-frame base */
    /* preserve_none: arguments in r12 to r15 too, which the callee need not keep */
    if ((i->opcode == X64OpCall || i->opcode == X64OpCallr) &&
        i->shift == X64CalleePreserveNone) {
        f.used |= X64_PRESERVE_NONE_WRITTEN & ~X64_REGISTER_BIT(Rbx);
        f.defines |= X64_PRESERVE_NONE_WRITTEN;
    } else if (i->opcode == X64OpTailcall && e && e->x64_context &&
               e->x64_context->preserves_none) {
        f.used |= X64_PRESERVE_NONE_WRITTEN & ~X64_REGISTER_BIT(Rbx);
    }
    if (i->opcode == X64OpResumeFrame) {
        if (e && e->walk_state && e->walk_state->frame_alignment <= 16)
            f = VCC_LITERAL(
                RecordEffects,
                .flags = RecordEffectBarrier); /* printer emits nothing */
        else if (!e || !e->walk_state)
            f.used |= X64_REGISTER_BIT(
                R12); /* unknown alignment may preserve its old value */
    } else if (i->opcode == X64OpPcmpstr) {
        f.defines |= X64_REGISTER_BIT((i->condition & 1) ? Rcx : Xmm0);
        if (!(i->condition & 2))
            f.used |= X64_REGISTER_BIT(Rax) | X64_REGISTER_BIT(Rdx);
    } else if (i->opcode == X64OpTls) {
        if (i->condition == 2) {
            f.defines = X64_CALL_DEFINED_REGISTERS;
            f.used = X64_CALL_USED_REGISTERS &
                     ~X64_REGISTER_BIT(Rdi); /* descriptor overwrites RDI */
            f.flags = X_CALL_FLAGS;
        } else if (i->condition == 1) {
            f.flags |=
                X_W; /* initial-exec uses addq, local-exec LEA does not */
        }
        if (e && target_is_win64(e->compile_context))
            f.defines |=
                X64_REGISTER_BIT(R11); /* Windows: _tls_index through r11 */
    } else if (i->opcode == X64OpRep) {
        if (i->condition)
            f.used |= X64_REGISTER_BIT(Rax);
        else
            f.defines |= X64_REGISTER_BIT(Rsi), f.used |= X64_REGISTER_BIT(Rsi);
    } else if (i->opcode == X64OpX87) {
        switch (i->condition) {
        case X64X87Ldt:
        case X64X87Ld:
        case X64X87Ild:
        case X64X87Ldcw:
            f.flags |= RecordEffectLoad;
            break;
        case X64X87Stpt:
        case X64X87Stp:
        case X64X87Istp:
        case X64X87Stcw:
            f.flags |= RecordEffectStore;
            break;
        case X64X87Ucomip:
            f.flags |= X_W;
            break;
        default:
            break;
        }
    }
    return f;
}

/* Separate one-byte control-flow view: unreachable cleanup need not decode
 * registers or inspect floating/implicit effects. Zero means opaque entry.
 */
const uint8_t *x64_flow_table()
{
    // NOLINTNEXTLINE(modernize-avoid-c-arrays): a table indexed by its designators
    static constexpr auto flow = common::indexed_table<uint8_t, X64OpCount>(
        {{X64OpFld, RecordFlowNext},         {X64OpLabel, RecordFlowEntry},
         {X64OpMov, RecordFlowNext},         {X64OpCmov, RecordFlowNext},
         {X64OpTestm, RecordFlowNext},       {X64OpMovi, RecordFlowNext},
         {X64OpLd, RecordFlowNext},          {X64OpLdx, RecordFlowNext},
         {X64OpStx, RecordFlowNext},         {X64OpSt, RecordFlowNext},
         {X64OpLea, RecordFlowNext},         {X64OpSti, RecordFlowNext},
         {X64OpStxi, RecordFlowNext},        {X64OpLeascale, RecordFlowNext},
         {X64OpAdd, RecordFlowNext},         {X64OpSub, RecordFlowNext},
         {X64OpAnd, RecordFlowNext},         {X64OpOr, RecordFlowNext},
         {X64OpXor, RecordFlowNext},         {X64OpImul, RecordFlowNext},
         {X64OpAdc, RecordFlowNext},         {X64OpSbb, RecordFlowNext},
         {X64OpAddi, RecordFlowNext},        {X64OpSubi, RecordFlowNext},
         {X64OpAndi, RecordFlowNext},        {X64OpOri, RecordFlowNext},
         {X64OpXori, RecordFlowNext},        {X64OpImuli, RecordFlowNext},
         {X64OpShli, RecordFlowNext},        {X64OpShri, RecordFlowNext},
         {X64OpSari, RecordFlowNext},        {X64OpRoli, RecordFlowNext},
         {X64OpShl, RecordFlowNext},         {X64OpShr, RecordFlowNext},
         {X64OpSar, RecordFlowNext},         {X64OpNeg, RecordFlowNext},
         {X64OpNot, RecordFlowNext},         {X64OpCmp, RecordFlowNext},
         {X64OpCmpm, RecordFlowNext},        {X64OpRmw, RecordFlowNext},
         {X64OpAlum, RecordFlowNext},        {X64OpCmpi, RecordFlowNext},
         {X64OpBt, RecordFlowNext},          {X64OpTest, RecordFlowNext},
         {X64OpTestr, RecordFlowNext},       {X64OpTesti, RecordFlowNext},
         {X64OpSetcc, RecordFlowNext},       {X64OpJmp, RecordFlowStop},
         {X64OpJcc, RecordFlowNext},         {X64OpCall, RecordFlowNext},
         {X64OpCallr, RecordFlowNext},       {X64OpCallm, RecordFlowNext},
         {X64OpTail, RecordFlowStop},        {X64OpTailcall, RecordFlowStop},
         {X64OpReturn, RecordFlowStop},      {X64OpPush, RecordFlowNext},
         {X64OpPop, RecordFlowNext},         {X64OpAdjsp, RecordFlowNext},
         {X64OpCqo, RecordFlowNext},         {X64OpIdiv, RecordFlowNext},
         {X64OpDiv, RecordFlowNext},         {X64OpMulw, RecordFlowNext},
         {X64OpSmulw, RecordFlowNext},       {X64OpUd2, RecordFlowNext},
         {X64OpTls, RecordFlowNext},         {X64OpGot, RecordFlowNext},
         {X64OpXchg, RecordFlowNext},        {X64OpXadd, RecordFlowNext},
         {X64OpCmpxchg, RecordFlowNext},     {X64OpMfence, RecordFlowNext},
         {X64OpBlendvb, RecordFlowNext},     {X64OpPcmpstr, RecordFlowNext},
         {X64OpRaw, RecordFlowEntry},        {X64OpBarrier, RecordFlowEntry},
         {X64OpPrologue, RecordFlowNext},    {X64OpFrameless, RecordFlowEntry},
         {X64OpLeal, RecordFlowNext},        {X64OpJmpr, RecordFlowEntry},
         {X64OpJmpm, RecordFlowEntry},       {X64OpJte, RecordFlowEntry},
         {X64OpNamed, RecordFlowEntry},      {X64OpEhmark, RecordFlowEntry},
         {X64OpBsf, RecordFlowNext},         {X64OpPopcnt, RecordFlowNext},
         {X64OpBlsr, RecordFlowNext},        {X64OpTzcnt, RecordFlowNext},
         {X64OpLzcnt, RecordFlowNext},       {X64OpBlsi, RecordFlowNext},
         {X64OpBlsmsk, RecordFlowNext},      {X64OpAndn, RecordFlowNext},
         {X64OpBsr, RecordFlowNext},         {X64OpBswap, RecordFlowNext},
         {X64OpCrc32, RecordFlowNext},       {X64OpExt, RecordFlowNext},
         {X64OpRep, RecordFlowNext},         {X64OpFadd, RecordFlowNext},
         {X64OpFsub, RecordFlowNext},        {X64OpFmul, RecordFlowNext},
         {X64OpFdiv, RecordFlowNext},        {X64OpFxor, RecordFlowNext},
         {X64OpFequal, RecordFlowNext},      {X64OpFsqrt, RecordFlowNext},
         {X64OpFcmp, RecordFlowNext},        {X64OpFsetcc, RecordFlowNext},
         {X64OpCvti2f, RecordFlowNext},      {X64OpCvtf2i, RecordFlowNext},
         {X64OpCvtf2f, RecordFlowNext},      {X64OpX87, RecordFlowNext},
         {X64OpResumeFrame, RecordFlowNext}, {X64OpProbe, RecordFlowNext},
         {X64OpFrameaddr, RecordFlowNext}});
    return flow.data();
}
} // namespace codegen

} // extern "C++"

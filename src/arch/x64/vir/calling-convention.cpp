/* x86-64 lowering of VIR: the SysV argument registers and the fixed operands of calls, parameters, switches and block copies.
 * ms: the Microsoft convention (Windows x64; PLAN-win64.md WIN2): argument g in its position's register (rcx rdx r8 r9 or
 * xmm0-xmm3), else at 16 + 8g above the frame base (the caller's 32 bytes of shadow space below it). */
module;

#include <bit>
#include <utility>
#include <stdint.h>
#include "common/fail.h"
#include "common/literal.h"

module codegen;

import :internal;
import :x64_lowering;

extern "C++" {

namespace codegen
{

X64Arguments::X64Arguments(const vir::Function *f, uint32_t signature, bool ms)
    : signature(&f->extra[signature]), ms(ms),
      result_address(vir::group_kind(f->extra[signature + 1]) ==
                     vir::VirGroupSret)
{
    at.word = result_address;
    at.general = 0;
}

X64Arguments::X64Arguments(const vir::Function *f, uint32_t signature, bool ms,
                           uint32_t group, const X64ArgumentPosition &at)
    : signature(&f->extra[signature]), ms(ms), group(group), at(at)
{
}

uint32_t X64Arguments::general_registers() const
{
    if (vir::signature_preserves_none(signature[0]))
        return X64_PRESERVE_NONE_ARGUMENTS.size();
    return 6;
}

uint8_t X64Arguments::general_register(bool is_small)
{
    if (!vir::signature_preserves_none(signature[0]))
        return static_cast<uint8_t>(
            x64_argument_register(static_cast<int>(at.general++)));
    uint32_t i = is_small ? 4 : 0;
    while (at.taken >> i & 1)
        i++;
    at.taken |= 1u << i;
    at.general++;
    return X64_PRESERVE_NONE_ARGUMENTS[i];
}

/* a group of one integer of 8 or 16 bits */
static bool group_is_small(uint32_t w0, uint32_t w1)
{
    return vir::group_kind(w0) == vir::VirGroupReg &&
           vir::group_piece_count(w0) == 1 && vir::group_size(w1) &&
           vir::group_size(w1) <= 2;
}

/* SysV: the group that begins goes on the stack, in memory or because its
   pieces do not all fit the registers left */
bool X64Arguments::group_is_stacked()
{
    uint32_t w0 = signature[3 + 2 * group], w1 = signature[4 + 2 * group];
    uint32_t pieces = vir::group_piece_count(w0), general = 0;
    for (uint32_t j = 0; j < pieces; j++)
        general += vir::group_class(w0, j) == vir::VirClassInt;
    if (vir::group_kind(w0) != vir::VirGroupMem &&
        at.general + general <= general_registers() &&
        at.vector + pieces - general <= 8 &&
        !(vir::signature_preserves_none(signature[0]) && general &&
          group_is_small(w0, w1) && at.taken >> 4 == 0x3f))
        return false;
    int align = 1 << vir::group_align_log2(w1);
    common::keep_max(stack_alignment, static_cast<uint32_t>(align));
    /* (from the area's start) */
    at.stack = common::align_up_power(at.stack - 16, align) + 16;
    return true;
}

bool X64Arguments::skip_empty_groups()
{
    while (group < vir::signature_group_count(signature[0])) {
        uint32_t w0 = signature[3 + 2 * group];
        if (vir::group_kind(w0) == vir::VirGroupMem ||
            vir::group_piece_count(w0))
            return true;
        group++;
    }
    return false;
}

X64Argument X64Arguments::next()
{
    if (result_address) {
        result_address = false;
        if (ms)
            return {.reg = Rcx};
        return {.reg = general_register(false)};
    }
    if (!skip_empty_groups())
        VBUG("an argument word past its signature's last");
    uint32_t w0 = signature[3 + 2 * group], w1 = signature[4 + 2 * group];
    bool memory = vir::group_kind(w0) == vir::VirGroupMem;
    bool general = memory || vir::group_class(w0, piece) == vir::VirClassInt;
    X64Argument out;
    if (ms) {
        /* (each piece a word: a record by reference its address, a vector of
           32 or 64 bytes a pointer per 16 bytes) */
        uint32_t word = at.word++;
        out.stack = 16 + 8 * static_cast<int>(word);
        if (word < 4 && general)
            out.reg = static_cast<uint8_t>(x64w_argreg(static_cast<int>(word)));
        else if (word < 4)
            out.reg = vir::register_make(1, word);
    } else {
        if (!piece)
            stacked = group_is_stacked();
        if (stacked) {
            out.stack = at.stack + 8 * static_cast<int>(piece);
            if (vir::group_flags(w0) & vir::GROUP_SECOND_WORD)
                out.stack += 8;
            if (memory)
                out.object_size = vir::group_size(w1);
        } else if (general) {
            out.reg = general_register(group_is_small(w0, w1));
        } else {
            out.reg = vir::register_make(1, at.vector++);
        }
    }
    piece++;
    if (memory || piece == vir::group_piece_count(w0)) {
        if (stacked)
            at.stack += static_cast<int>((vir::group_size(w1) + 7) & ~7u);
        group++;
        piece = 0;
    }
    return out;
}

bool x64_vir_preserve_none_overflows(const vir::Function *f, uint32_t sig)
{
    if (vir::signature_is_variadic(f->extra[sig]))
        return true;
    X64Arguments arguments(f, sig, false);
    while (arguments.more()) {
        const X64Argument word = arguments.next();
        /* (a record in memory is on the stack in any convention) */
        if (word.reg == vir::VirRegisterNone && !word.object_size)
            return true;
    }
    return false;
}

void x64_vir_parameters_place(VirbuildContext *builder, X64VirContext *context)
{
    const vir::Function *f = context->function;
    builder->lowering_parameters.resize_for_overwrite(
        vir::signature_group_count(f->extra[f->signature]) + 1);
    context->parameters = builder->lowering_parameters.data();
    X64Arguments arguments(f, f->signature, context->ms);
    while (arguments.more()) {
        if (arguments.begins_group())
            builder->lowering_parameters[arguments.group_index()] =
                arguments.position();
        arguments.next();
    }
}

X64Argument x64_vir_parameter(const X64VirContext *context, const vir::Insn *i)
{
    const vir::Function *f = context->function;
    if (i->a == vir::GROUP_RESULT) {
        if (vir::group_kind(f->extra[f->signature + 1]) != vir::VirGroupSret)
            VBUG("the address of a result that is not in memory");
        return X64Arguments(f, f->signature, context->ms).next();
    }
    X64Arguments arguments(f, f->signature, context->ms, i->a,
                           context->parameters[i->a]);
    for (uint32_t k = 0; k < i->b; k++)
        arguments.next();
    return arguments.next();
}

static uint8_t x64_vir_return_register(uint32_t group, uint32_t piece)
{
    bool fp = vir::group_class(group, piece) != vir::VirClassInt;
    bool second =
        piece && (vir::group_class(group, 0) != vir::VirClassInt) == fp;
    if (fp && vir::group_class(group, piece) >= vir::VirClassV128 && piece) {
        /* (a vector of 32 or more bytes split into xmm, ymm or zmm registers:
           xmm0 and on, the piece's register; Windows x64's of 32 or 64 bytes
           too) */
        return vir::register_make(1, piece);
    }
    if (fp) {
        return vir::register_make(1, second);
    }
    if (second) {
        return Rdx;
    }
    return Rax;
}

/* the registers, as bits of the save masks, that hold the result: of
   preserve_most and preserve_all, which give back every other one */
uint32_t x64_vir_result_registers(const vir::Function *f)
{
    uint32_t group = f->extra[f->signature + 1];
    if (vir::group_kind(group) != vir::VirGroupReg)
        return 0;
    uint32_t registers = 0;
    for (uint32_t i = 0; i < vir::group_piece_count(group); i++) {
        uint8_t r = x64_vir_return_register(group, i);
        uint32_t number = r;
        if (vir::register_class_of(r))
            number = Xmm0 + (r & 63u);
        registers |= UINT32_C(1) << number;
    }
    return registers;
}

/* Microsoft x64 keeps only the low 128 bits of xmm6-xmm15 across a call: a
   256- or 512-bit value in one of them would come back with its upper half
   undefined.  A function with such values and a call is not offered them (a
   128-bit one still is; the call's clobbers are below) */
void x64_vir_ms_wide_registers_restrict(const vir::Function *f, int vector_size,
                                        bool ms, vir::TargetRegisters *regs)
{
    if (vector_size <= 16)
        return;
    bool calls = false, ms_calls = false;
    for (const auto &insn : common::vspan(f->insns, f->insn_count)) {
        calls |= vir::op_is_call(insn.op) || insn.op == vir::Op::Memcpy ||
                 insn.op == vir::Op::Memset;
        if (insn.op == vir::Op::Call || insn.op == vir::Op::Invoke)
            ms_calls |= vir::signature_is_ms(f->extra[insn.b]);
    }
    if (calls && (ms || ms_calls)) {
        regs->alloc[1] &= (1u << 6) - 1;
        regs->callee[1] = 0;
    }
}

/* what does not have its value at the call any more in a landing pad: the unwinder
   brings back the callee-saved registers of the target's own convention, rsi and rdi
   too on Windows.  Not xmm6-xmm15 there: a cleanup pad runs inside the unwinder
   (runtime/seh-pad.S), with its vector registers */
static void unwound_registers_clobber(vir::RegisterConstraint *x, bool windows)
{
    x->clobbered[0] |= X64_TEMPORARIES;
    if (windows)
        x->clobbered[0] &= ~((1u << Rsi) | (1u << Rdi));
    x->clobbered[1] |= ((1u << 14) - 1) | X64_VIR_HIGH_VECTORS;
}

/* in's two operands may trade places: it takes the register of whichever dies.  (Not scalar
   additions of integers, which are lea and have a destination of their own.) */
/* in adds an index to a local array's address, which an access has as its operand's base
   (slot_index_fold) */
bool x64_vir_indexes_slot(const vir::Function *f, const vir::Insn &in)
{
    int64_t k = 0;

    return f->target == vir::Target::X8664linux && in.op == vir::Op::Ptradd &&
           x64_vir_is_frame_operand(f, in.a) &&
           !x64_vir_value_immediate(f, in.b, &k);
}

/* in is arithmetic on a scalar float and a constant, or a compare with one, that can read the
   constant from memory: its second operand, and of a compare the one that ucomiss reads there.
   Not 0.0, which is made with one instruction and no load */
bool x64_vir_reads_float_constant(const X64VirContext *target,
                                  const vir::Function *f, const vir::Insn &in)
{
    constexpr uint32_t GREATER = 4, GREATER_EQUAL = 5; /* (fcmp's conditions) */

    switch (in.op) {
    case vir::Op::Fadd:
    case vir::Op::Fsub:
    case vir::Op::Fmul:
    case vir::Op::Fdiv:
        break;
    case vir::Op::Fcmp:
        if ((in.flags & 15U) != GREATER && (in.flags & 15U) != GREATER_EQUAL)
            return false;
        break;
    default:
        return false;
    }
    /* (Windows' functions have no pool: x64_vir_constant_materialize) */
    if (target && target_is_win64(target->context->compile_context))
        return false;
    const vir::Insn &constant = f->insns[in.b];
    return f->target == vir::Target::X8664linux &&
           constant.op == vir::Op::Fconst &&
           (constant.type == vir::Type::F32 ||
            constant.type == vir::Type::F64) &&
           (constant.b || constant.c);
}

static bool x64_vir_operands_commute(const vir::Insn &in)
{
    switch (in.op) {
    case vir::Op::Addc:
    case vir::Op::Mul:
    case vir::Op::And:
    case vir::Op::Or:
    case vir::Op::Xor:
    case vir::Op::Fadd:
    case vir::Op::Fmul:
        return true;
    case vir::Op::Add:
    case vir::Op::Umulhi:
        return vir::type_is_vector(in.type);
    case vir::Op::X86:
        return vir::type_size(in.type) == 16 &&
               !(in.c & (X64X86Shift | X64X86Unary | X64X86Immediate)) &&
               x64_vir_vector_commutes(x64_x86_code_mnemonic(in.c));
    default:
        return false;
    }
}

/* v is an integer load that one instruction reads, whose operand it may be */
static bool vir_is_loaded_once(const X64VirContext *context,
                               const vir::Function *f, uint32_t v)
{
    const vir::Insn &in = f->insns[v];

    return in.op == vir::Op::Load && !(in.flags & vir::VirInsnFlagVol) &&
           context->uses[v] == 1 &&
           vir::type_size(in.type) == 1u << vir::insn_width_log2(in.flags);
}

/* a value loaded right in front of the one operation that reads it is its second operand where the
   two commute: that one may stay in memory, and the first one's register is the result's */
void x64_vir_loaded_operands_exchange(const X64VirContext *context,
                                      vir::Function *f)
{
    for (uint32_t i = f->constant_count; i < f->insn_count; i++) {
        vir::Insn &in = f->insns[i];
        const bool commutes =
            in.op == vir::Op::Add || x64_vir_operands_commute(in);

        if (commutes && !vir::type_is_vector(in.type) &&
            !vir::register_class(in.type) && in.b >= f->constant_count &&
            in.b != in.a && vir_is_loaded_once(context, f, in.a) &&
            (in.a == i - 1 || !vir_is_loaded_once(context, f, in.b)))
            std::swap(in.a, in.b);
    }
}

void x64_vir_fixed_registers_get(const vir::Function *f, uint32_t v,
                                 vir::RegisterConstraint *x, void *ctx)
{
    const vir::Insn *i = &f->insns[v];
    const auto *target = static_cast<const X64VirContext *>(ctx);
    bool r10 = target && target->scratch_register10;
    bool windows = target && target_is_win64(target->context->compile_context);
    if (i->op == vir::Op::Param) {
        x->result = x64_vir_parameter(target, i).reg;
    } else if (i->op == vir::Op::Setjmp) {
        /* 0 or 1 in eax; a longjmp back leaves no register as it was */
        x->result = Rax;
        x->clobbered[0] = UINT16_MAX;
        x->clobbered[1] = ((1u << 14) - 1) | X64_VIR_HIGH_VECTORS;
    } else if (i->op == vir::Op::Acas) {
        x->operand_count = 3;
        x->operands[1] = Rax;
        x->result = Rax;
        x->clobbered[0] = 1u << Rax;
    } else if ((i->op == vir::Op::Store || i->op == vir::Op::Load ||
                i->op == vir::Op::Aload) &&
               x64::vir_is_direct_operand(target, f, i->a,
                                          x64::vir_is_integer_load(*i))) {
        /* The displacement is part of the memory operand. */
        if (i->op == vir::Op::Store) {
            x->operand_count = 2;
        } else {
            x->operand_count = 1;
        }
        x->mem = 1;
        int64_t k = 0;
        if (x64::vir_store_immediate(f, i, &k))
            x->mem |= 2;
    } else if (x64::vir_store_immediate(f, i, nullptr)) {
        /* (movl $100, (%rax): the constant needs no register) */
        x->operand_count = 2;
        x->mem = 2;
    } else if (i->op == vir::Op::Switch && r10) {
        /* A private dense selector can be produced directly in the dispatch
		 * register. Range chains and shared selectors keep their original. */
        if (target->uses[i->a] == 1 &&
            vir::switch_is_dense(f, i, nullptr, nullptr)) {
            x->operand_count = 1;
            x->operands[0] = R10;
            x->clobbered[0] = UINT64_C(1) << R10;
        } else
            x->edge_clobbered[0] = UINT64_C(1) << R10;
    } else if (i->op == vir::Op::Memcpy || i->op == vir::Op::Memset) {
        x->operand_count = 3;
        if (x64_vir_memory_block_is_small(f, i)) {
            x->mem = 4; /* immediate count */
            if (x64_vir_is_frame_operand(f, i->a))
                x->mem |= 1;
            if (i->op == vir::Op::Memset || x64_vir_is_frame_operand(f, i->b))
                x->mem |= 2;
            return;
        }
        x->operands[0] = Rdi;
        if (i->op == vir::Op::Memset) {
            x->operands[1] = Rax;
        } else {
            x->operands[1] = Rsi;
        }
        x->operands[2] = Rcx;
        x->clobbered[0] = (1u << Rdi) | (1u << Rcx) |
                          (i->op == vir::Op::Memcpy ? 1u << Rsi : 0);
    } else if (i->op == vir::Op::Landingpad) {
        unwound_registers_clobber(x, windows);
    } else if (vir::op_is_call(i->op)) {
        uint32_t n = f->extra[i->c];
        bool callms = vir::signature_is_ms(f->extra[i->b]);
        /* (arguments past the constraint's operands are in memory: the call's
           lowering loads one that has a register) */
        if (n + 1 > vir::REGISTER_CONSTRAINT_MAX) {
            n = vir::REGISTER_CONSTRAINT_MAX - 1;
            x->flags |= vir::VirConstraintFlagRestMemory;
        }
        x->operand_count = static_cast<uint8_t>(n + 1);
        X64Arguments arguments(f, i->b, callms);
        for (uint32_t k = 0; k < n; k++) {
            X64Argument argument = arguments.next();
            x->operands[k + 1] = argument.reg;
            /* (a record copied to the stack from a slot: the copy reads
               the slot itself) */
            if (x->operands[k + 1] == vir::VirRegisterNone &&
                (!argument.object_size ||
                 f->insns[f->extra[i->c + 1 + k]].op == vir::Op::Slotaddr))
                x->mem |= 1u << (k + 1);
        }
        const vir::Insn *callee = &f->insns[i->a];
        if (callee->op == vir::Op::Symaddr &&
            (reference_kind(callee->a) < CodegenReferenceTlsLe ||
             reference_kind(callee->a) == CodegenReferenceTlsGd) &&
            !callee->b && !callee->c)
            x->mem |= 1;
        if (r10) {
            x->clobbered[0] = X64_TEMPORARIES;
        } else {
            x->clobbered[0] = X64_TEMPORARIES & ~(1u << R10);
        }
        x->clobbered[1] = ((1u << 14) - 1) | X64_VIR_HIGH_VECTORS;
        if (target && target->saves_registers && target->saves_registers[v])
            x->clobbered[0] = x->clobbered[1] = 0;
        if (callms) { /* a Microsoft callee keeps rsi, rdi and xmm6-xmm15 */
            x->clobbered[0] &= ~((1u << Rsi) | (1u << Rdi));
            x->clobbered[1] = ((1u << 6) - 1) | X64_VIR_HIGH_VECTORS;
        }
        if (vir::signature_preserves_none(f->extra[i->b]))
            x->clobbered[0] |= X64_PRESERVE_NONE_WRITTEN;
        if (i->op ==
            vir::Op::Invoke) /* (its pad reads what the unwinder kept) */
            unwound_registers_clobber(x, windows);
        /* The second return resumes at this call. Keep every live value
		 * recoverable from its own frame slot or by rematerialization. */
        if (target && target->has_returns_twice &&
            virbuild_call_returns_twice(target->context, callee)) {
            x->clobbered[0] = UINT16_MAX;
            x->clobbered[1] = ((1u << 14) - 1) | X64_VIR_HIGH_VECTORS;
        }
        /* (an invoke ends its block: its lowering moves the result, 8.8) */
        if (i->type != vir::Type::Void && i->type != vir::Type::Multi &&
            i->op == vir::Op::Call) {
            if (vir::register_class(i->type)) {
                x->result = vir::register_make(1, 0);
            } else {
                x->result = Rax;
            }
        }
    } else if (i->op == vir::Op::Asm || i->op == vir::Op::Asmgoto) {
        codegen::vir_asm_fixed_get(f, i, x);
    } else if (i->op == vir::Op::Proj && f->insns[i->a].op == vir::Op::Asm) {
        x->result = codegen::vir_asm_output_register(f, &f->insns[i->a], i->b);
    } else if (i->op == vir::Op::Proj &&
               f->insns[i->a].op == vir::Op::Landingpad) {
        if (i->b) {
            x->result = Rdx;
        } else {
            x->result = Rax;
        } /* the exception, the selector */
    } else if (i->op == vir::Op::Proj &&
               f->insns[i->a].op == vir::Op::Umulwide) {
        x->result = Rax;
        if (i->b)
            x->result = Rdx;
    } else if (i->op == vir::Op::Umulwide) {
        x->operand_count = 2;
        x->operands[0] = Rax;
        x->clobbered[0] = (1u << Rax) | (1u << Rdx);
    } else if (i->op == vir::Op::Proj) {
        x->result =
            x64_vir_return_register(f->extra[f->insns[i->a].b + 1], i->b);
    } else if (i->op == vir::Op::Ret && f->extra[i->c]) {
        x->operand_count = static_cast<uint8_t>(f->extra[i->c]);
        for (uint32_t j = 0; j < x->operand_count; j++)
            x->operands[j] =
                x64_vir_return_register(f->extra[f->signature + 1], j);
    } else if (!vir::type_is_vector(i->type) &&
               (i->op == vir::Op::Sdiv || i->op == vir::Op::Udiv ||
                i->op == vir::Op::Srem || i->op == vir::Op::Urem ||
                i->op == vir::Op::Smulhi || i->op == vir::Op::Umulhi)) {
        x->operand_count = 2;
        x->operands[0] = Rax;
        if (i->op == vir::Op::Srem || i->op == vir::Op::Urem ||
            i->op == vir::Op::Smulhi || i->op == vir::Op::Umulhi) {
            x->result = Rdx;
        } else {
            x->result = Rax;
        }
        x->clobbered[0] = (1u << Rax) | (1u << Rdx);
    } else if (i->op == vir::Op::Shl || i->op == vir::Op::Lshr ||
               i->op == vir::Op::Ashr || i->op == vir::Op::Rotl) {
        x->operand_count = 2;
        int64_t k = 0;
        if (x64_vir_value_immediate(f, i->b, &k) && k >= 0 &&
            k < (i->type == vir::Type::I32 ? 32 : 64))
            x->mem = 2;
        else if (!target || !target->bmi2)
            x->operands[1] = Rcx;
    }
    if (x64::vir_clears_upper_lane(f, *i)) {
        x->operand_count = 2;
        x->mem = 2;
    }
    if (x64_vir_is_constant_splat(f, i) ||
        x64_vir_is_constant_float(f, *i)) { /* (from memory, or made) */
        x->operand_count = 1;
        x->mem |= 1;
    }
    int64_t k = 0;
    if (!vir::register_class(i->type) &&
        (i->op == vir::Op::Add || i->op == vir::Op::Sub ||
         i->op == vir::Op::Ptradd || i->op == vir::Op::Psub ||
         i->op == vir::Op::And || i->op == vir::Op::Or ||
         i->op == vir::Op::Xor || i->op == vir::Op::Mul ||
         i->op == vir::Op::Icmp || i->op == vir::Op::Addc ||
         i->op == vir::Op::Subb) &&
        x64_vir_value_immediate(f, i->b, &k)) {
        x->operand_count = 2;
        x->mem |= 2;
    }
    if (x64_vir_indexes_slot(f, *i)) {
        x->operand_count = 2;
        x->mem |= 1;
    }
    if (x64_vir_reads_float_constant(target, f,
                                     *i)) { /* (from the function's pool) */
        x->operand_count = 2;
        x->mem |= 2;
    }
    /* Prefer the dying first input for x86's destructive operations: the SSE
	 * ones on vectors too, which would else copy through a scratch. */
    if (vir::type_is_vector(i->type) &&
        ((i->op == vir::Op::X86 && vir::register_class(f->insns[i->a].type) ==
                                       vir::register_class(i->type)) ||
         i->op == vir::Op::Add || i->op == vir::Op::Sub ||
         i->op == vir::Op::Mul || i->op == vir::Op::And ||
         i->op == vir::Op::Or || i->op == vir::Op::Xor ||
         i->op == vir::Op::Umulhi || i->op == vir::Op::Lshr))
        x->flags |= vir::VirConstraintFlagTied;
    if (x64_vir_operands_commute(*i))
        x->flags |= vir::VirConstraintFlagCommutative;
    switch (i->op) {
    case vir::Op::Crc32c64:
    case vir::Op::Addc:
    case vir::Op::Subb:
    case vir::Op::Sub:
    case vir::Op::Psub:
    case vir::Op::And:
    case vir::Op::Or:
    case vir::Op::Xor:
    case vir::Op::Neg:
    case vir::Op::Not:
    case vir::Op::Rotl:
    case vir::Op::Ext:
    case vir::Op::Trunc:
    case vir::Op::P2i:
    case vir::Op::I2p:
    case vir::Op::Fadd:
    case vir::Op::Fsub:
    case vir::Op::Fmul:
    case vir::Op::Fdiv:
    case vir::Op::Fmin:
    case vir::Op::Fmax:
    case vir::Op::Vhalf: /* (the low half is in place) */
    case vir::Op::Vwiden:
    case vir::Op::Vnarrow:
        x->flags |= vir::VirConstraintFlagTied;
        break;
    case vir::Op::Bitcast: /* (the same bits: no instruction in place) */
        if (vir::register_class(f->insns[i->a].type) ==
            vir::register_class(i->type))
            x->flags |= vir::VirConstraintFlagTied;
        break;
    case vir::Op::Vbitsel:
        /* (of floats: made over the mask, one move less than beside it) */
        if (vir::type_element(i->type) == vir::Type::F32 ||
            vir::type_element(i->type) == vir::Type::F64)
            x->flags |= vir::VirConstraintFlagTied;
        break;
    case vir::Op::Vshuffle:
        /* (pshufd and its kin have a destination of their own) */
        if (x64_vir_shuffle_in_place(f, *i))
            x->flags |= vir::VirConstraintFlagTied;
        break;
    case vir::Op::Select:
        /* (cmov writes over one of its two values, with the condition either way around) */
        if (!vir::register_class(i->type))
            x->flags |= vir::VirConstraintFlagOverChoice;
        break;
    case vir::Op::Mul:
        /* (by a constant, lea and imul have a destination of their own; shl has none) */
        if (!(x->mem & 2) || std::has_single_bit(static_cast<uint64_t>(k)))
            x->flags |= vir::VirConstraintFlagTied;
        break;
    case vir::Op::Add:
        /* (an operand in memory: `addl (%rdi), %edx`, where lea wants it in a register) */
        /* (nor can it be an lea whose carry is asked for) */
        if (target && !vir_is_loaded_once(target, f, i->a) &&
            target->uses[i->a] == 1 && vir_is_loaded_once(target, f, i->b))
            x->flags |= vir::VirConstraintFlagTied;
        else if ((target && (vir_is_loaded_once(target, f, i->a) ||
                             vir_is_loaded_once(target, f, i->b))) ||
                 (v + 1 < f->insn_count &&
                  f->insns[v + 1].op == vir::Op::Carry))
            x->flags |=
                vir::VirConstraintFlagTied | vir::VirConstraintFlagCommutative;
        break;
    case vir::Op::Shl:
    case vir::Op::Lshr:
    case vir::Op::Ashr:
        /* (shlx and its kin have a destination of their own) */
        if (!target || !target->bmi2 || (x->mem & 2))
            x->flags |= vir::VirConstraintFlagTied;
        break;
    default:
        break;
    }
}

namespace x64
{
bool vir_call_has_stack_arguments(const vir::Function *f, const vir::Insn &call)
{
    X64Arguments arguments(f, call.b, vir::signature_is_ms(f->extra[call.b]));
    bool stacked = false;

    for (uint32_t k = 0; k < f->extra[call.c] && !stacked; k++)
        stacked = arguments.next().reg == vir::VirRegisterNone;
    return stacked;
}

uint32_t vir_stack_argument_alignment(const vir::Function *f, uint32_t sig)
{
    X64Arguments arguments(f, sig, false);
    while (arguments.more())
        arguments.next();
    return arguments.alignment();
}

/* rdi..r9 past the named ones, then xmm0-xmm7 past them when al says vector registers
   were used (as x64_params) */
void vir_variadic_save_area_store(X64VirContext *context)
{
    CodegenContext *e = context->context;
    X64LoweringContext *x64_lowering_context = e->x64_context;
    uint32_t skip = virbuild_walk_label_new(e);
    Record *j = nullptr;

    /* (after the named arguments) */
    X64Arguments arguments(context->function, context->function->signature,
                           false);
    while (arguments.more())
        arguments.next();
    int gp = static_cast<int>(arguments.position().general),
        fp = static_cast<int>(arguments.position().vector);
    x64_lowering_context->general_register_arguments = gp,
    x64_lowering_context->float_register_arguments = fp;
    x64_lowering_context->stack_argument_bytes =
        arguments.position().stack - 16;
    x64_lowering_context->variadic_save_slot =
        virbuild_walk_slot_permanent(e, 48 + 128, 16);
    for (int k = gp; k < 6; k++) {
        CodegenLvalue d =
            x64_fr(x64_lowering_context->variadic_save_slot + 8 * k);

        x64_record_emit_memory(e, X64OpSt, 8, x64_argument_register(k), &d,
                               false);
    }
    /* (-mgeneral-regs-only, -mno-sse: no vector register is saved or read; va_start puts
       fp_offset past them, so a double comes from the overflow area, as clang's) */
    if (x64_target_has_no_simd(e))
        return;
    x64_record_emit_three_registers(e, X64OpTest, 1, X64RegisterNone, Rax,
                                    X64RegisterNone);
    j = x64_record_emit(e, X64OpJcc);
    j->condition = X64ConditionE;
    j->label = skip;
    for (int k = fp; k < 8; k++) {
        CodegenLvalue d =
            x64_fr(x64_lowering_context->variadic_save_slot + 48 + 16 * k);

        x64_record_emit_memory(e, X64OpSt, 16, Xmm0 + k, &d, false);
    }
    x64_label(e, skip);
}

/* the va_list at ap: gp_offset, fp_offset, overflow_arg_area, reg_save_area (as x64_va_start) */
void vir_va_start_lower(X64VirContext *context, int ap)
{
    CodegenContext *e = context->context;
    X64LoweringContext *x64_lowering_context = e->x64_context;
    int t = context->general_temporary;
    auto field = [&](int64_t offset) {
        return VCC_LITERAL(CodegenLvalue, .kind = CodegenLvalueRegister,
                           .register_number = static_cast<uint8_t>(ap),
                           .offset = offset);
    };
    CodegenLvalue gpo = field(0), fpo = field(4), ov = field(8), rs = field(16);
    CodegenLvalue sa = x64_fr(x64_lowering_context->variadic_save_slot),
                  oa = x64_fr(16 + x64_lowering_context->stack_argument_bytes);

    x64_record_emit_move_immediate(
        e, t, 8 * x64_lowering_context->general_register_arguments);
    x64_record_emit_memory(e, X64OpSt, 4, t, &gpo, false);
    int fp_offset = 48 + 16 * x64_lowering_context->float_register_arguments;

    if (x64_target_has_no_simd(e))
        fp_offset = 48 + 16 * 8;
    x64_record_emit_move_immediate(e, t, fp_offset);
    x64_record_emit_memory(e, X64OpSt, 4, t, &fpo, false);
    x64_record_emit_memory(e, X64OpLea, 8, t, &oa, false);
    x64_record_emit_memory(e, X64OpSt, 8, t, &ov, false);
    x64_record_emit_memory(e, X64OpLea, 8, t, &sa, false);
    x64_record_emit_memory(e, X64OpSt, 8, t, &rs, false);
}
} // namespace x64
} // namespace codegen

} // extern "C++"

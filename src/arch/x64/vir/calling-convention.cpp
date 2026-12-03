/* x86-64 lowering of VIR: the SysV argument registers and the fixed operands of calls, parameters, switches and block copies.
 * ms: the Microsoft convention (Windows x64; PLAN-win64.md WIN2): argument g in its position's register (rcx rdx r8 r9 or
 * xmm0-xmm3), else at 16 + 8g above the frame base (the caller's 32 bytes of shadow space below it). */

#include "lowering-internal.h"

/* Call words start with the hidden destination for a memory result. */
VPRIV uint32_t x64_vir_param_word(const vir::Function *f, const vir::Insn *i)
{
    if (i->a == VIR_GROUP_RESULT)
        return 0;
    uint32_t word = i->b + (VIR_GROUP_KIND(f->extra[f->signature + 1]) ==
                            vir::VIR_GROUP_SRET);
    for (uint32_t k = 0; k < i->a; k++) {
        uint32_t group = f->extra[f->signature + 3 + 2 * k];
        word += VIR_GROUP_KIND(group) == vir::VIR_GROUP_MEM
                    ? 1
                    : VIR_GROUP_PIECE_COUNT(group);
    }
    return word;
}

VPRIV uint8_t x64_vir_argument_register(const vir::Function *f, uint32_t sig,
                                        uint32_t word, int *stack, bool ms)
{
    bool sret = VIR_GROUP_KIND(f->extra[sig + 1]) == vir::VIR_GROUP_SRET;
    uint32_t ni = sret, nf = 0;
    int off = 16;
    /* (Microsoft: the hidden result pointer is the first word, in rcx; each argument one word,
       a record by reference its address) */
    if (sret && !word) {
        *stack = 16;
        if (ms)
            return RCX;
        return RDI;
    }
    uint32_t g = word - sret;
    if (ms) {
        /* (the group and piece of this word: a vector of 32 or 64 bytes is a pointer per
           16 bytes) */
        uint32_t piece = g, k = 0;
        for (; k + 1 < VIR_SIGNATURE_GROUP_COUNT(f->extra[sig]); k++) {
            uint32_t wk = f->extra[sig + 3 + 2 * k], words = 1;
            if (VIR_GROUP_KIND(wk) != vir::VIR_GROUP_MEM &&
                VIR_GROUP_PIECE_COUNT(wk) > 1)
                words = VIR_GROUP_PIECE_COUNT(wk);
            if (piece < words)
                break;
            piece -= words;
        }
        uint32_t w0 = f->extra[sig + 3 + 2 * k];
        bool fp = VIR_GROUP_KIND(w0) != vir::VIR_GROUP_MEM &&
                  VIR_GROUP_CLASS(w0, piece) != vir::VIR_CLASS_INT;
        *stack = 16 + 8 * static_cast<int>(word);
        if (word >= 4) {
            return vir::VIR_REGISTER_NONE;
        } else if (fp) {
            return VIR_REGISTER_MAKE(1, word);
        } else {
            return static_cast<uint8_t>(x64w_argreg(static_cast<int>(word)));
        }
    }
    for (uint32_t k = 0; k < VIR_SIGNATURE_GROUP_COUNT(f->extra[sig]); k++) {
        uint32_t w0 = f->extra[sig + 3 + 2 * k], w1 = f->extra[sig + 4 + 2 * k];
        uint32_t pieces = VIR_GROUP_PIECE_COUNT(w0), gp = 0;
        for (uint32_t j = 0; j < pieces; j++)
            gp += VIR_GROUP_CLASS(w0, j) == vir::VIR_CLASS_INT;
        bool memory = VIR_GROUP_KIND(w0) == vir::VIR_GROUP_MEM;
        uint32_t words;
        if (memory) {
            words = 1;
        } else {
            words = pieces;
        }
        if (memory || ni + gp > 6 || nf + pieces - gp > 8) {
            int align = 1 << VIR_GROUP_ALIGN_LOG2(w1);
            off = ((off - 16 + align - 1) & -align) +
                  16; /* (from the area's start) */
            if (g < words) {
                *stack = static_cast<int>(off + 8 * static_cast<int>(g));
                return vir::VIR_REGISTER_NONE;
            }
            off += (VIR_GROUP_SIZE(w1) + 7) & ~7u;
        } else {
            for (uint32_t j = 0; j < pieces; j++) {
                uint8_t reg = static_cast<uint8_t>(
                    VIR_GROUP_CLASS(w0, j) == vir::VIR_CLASS_INT
                        ? x64_argument_register(static_cast<int>(ni++))
                        : VIR_REGISTER_MAKE(1, nf++));
                if (j == g)
                    return reg;
            }
        }
        g -= words;
    }
    return vir::VIR_REGISTER_NONE;
}

VPRIV uint32_t x64_vir_stack_object_size(const vir::Function *f, uint32_t sig,
                                         uint32_t word, bool ms)
{
    if (ms)
        return 0; /* (Microsoft: a record in memory is passed by its address) */
    bool sret = VIR_GROUP_KIND(f->extra[sig + 1]) == vir::VIR_GROUP_SRET;
    if (sret && !word)
        return 0;
    word -= sret;
    for (uint32_t k = 0; k < VIR_SIGNATURE_GROUP_COUNT(f->extra[sig]); k++) {
        uint32_t at = sig + 3 + 2 * k;
        bool mem = VIR_GROUP_KIND(f->extra[at]) == vir::VIR_GROUP_MEM;
        uint32_t n = mem ? 1 : VIR_GROUP_PIECE_COUNT(f->extra[at]);
        if (word < n) {
            if (mem) {
                return VIR_GROUP_SIZE(f->extra[at + 1]);
            } else {
                return 0;
            }
        }
        word -= n;
    }
    return 0;
}

static uint8_t x64_vir_return_register(uint32_t group, uint32_t piece)
{
    bool fp = VIR_GROUP_CLASS(group, piece) != vir::VIR_CLASS_INT;
    bool second =
        piece && (VIR_GROUP_CLASS(group, 0) != vir::VIR_CLASS_INT) == fp;
    if (fp && VIR_GROUP_CLASS(group, piece) >= vir::VIR_CLASS_V128 && piece) {
        /* (a vector of 32 or more bytes split into xmm, ymm or zmm registers:
           xmm0 and on, the piece's register; Windows x64's of 32 or 64 bytes
           too) */
        return VIR_REGISTER_MAKE(1, piece);
    } else if (fp) {
        return VIR_REGISTER_MAKE(1, second);
    } else if (second) {
        return RDX;
    } else {
        return RAX;
    }
}

VPRIV void x64_vir_fixed_registers_get(const vir::Function *f, uint32_t v,
                                       vir::RegisterConstraint *x, void *ctx)
{
    const vir::Insn *i = &f->insns[v];
    const x64_vir_context *target = static_cast<const x64_vir_context *>(ctx);
    bool r10 = target && target->scratch_register10, ms = target && target->ms;
    if (i->op == vir::VIR_OP_PARAM) {
        int stack;
        x->result = x64_vir_argument_register(
            f, f->signature, x64_vir_param_word(f, i), &stack, ms);
    } else if (i->op == vir::VIR_OP_SETJMP) {
        /* 0 or 1 in eax; a longjmp back leaves no register as it was */
        x->result = RAX;
        x->clobbered[0] = UINT16_MAX;
        x->clobbered[1] = ((1u << 14) - 1) | X64_VIR_HIGH_VECTORS;
    } else if (i->op == vir::VIR_OP_ACAS) {
        x->operand_count = 3;
        x->operands[1] = RAX;
        x->result = RAX;
        x->clobbered[0] = 1u << RAX;
    } else if ((i->op == vir::VIR_OP_STORE || i->op == vir::VIR_OP_LOAD ||
                i->op == vir::VIR_OP_ALOAD) &&
               x64_vir_is_frame_operand(f, i->a)) {
        /* The displacement is part of the memory operand. */
        if (i->op == vir::VIR_OP_STORE) {
            x->operand_count = 2;
        } else {
            x->operand_count = 1;
        }
        x->mem = 1;
    } else if (i->op == vir::VIR_OP_SWITCH && r10) {
        /* A private dense selector can be produced directly in the dispatch
		 * register. Range chains and shared selectors keep their original. */
        if (target->uses[i->a] == 1 &&
            vir::switch_is_dense(f, i, nullptr, nullptr)) {
            x->operand_count = 1;
            x->operands[0] = R10;
            x->clobbered[0] = UINT64_C(1) << R10;
        } else
            x->edge_clobbered[0] = UINT64_C(1) << R10;
    } else if (i->op == vir::VIR_OP_MEMCPY || i->op == vir::VIR_OP_MEMSET) {
        x->operand_count = 3;
        if (x64_vir_memory_block_is_small(f, i)) {
            x->mem = 4; /* immediate count */
            if (x64_vir_is_frame_operand(f, i->a))
                x->mem |= 1;
            if (i->op == vir::VIR_OP_MEMSET ||
                x64_vir_is_frame_operand(f, i->b))
                x->mem |= 2;
            return;
        }
        x->operands[0] = RDI;
        if (i->op == vir::VIR_OP_MEMSET) {
            x->operands[1] = RAX;
        } else {
            x->operands[1] = RSI;
        }
        x->operands[2] = RCX;
        x->clobbered[0] = (1u << RDI) | (1u << RCX) |
                          (i->op == vir::VIR_OP_MEMCPY ? 1u << RSI : 0);
    } else if (
        i->op ==
        vir::
            VIR_OP_LANDINGPAD) { /* (the unwinder keeps only the callee-saved registers) */
        x->clobbered[0] = UINT16_MAX;
        x->clobbered[1] = ((1u << 14) - 1) | X64_VIR_HIGH_VECTORS;
    } else if (vir::op_is_call(i->op)) {
        uint32_t n = f->extra[i->c];
        bool callms = vir::signature_is_ms(f->extra[i->b]);
        /* (arguments past the constraint's operands are all on the stack:
           x64_vir_function_lower checks it) */
        if (n + 1 > VIR_REGISTER_CONSTRAINT_MAX) {
            n = VIR_REGISTER_CONSTRAINT_MAX - 1;
            x->flags |= vir::VIR_CONSTRAINT_FLAG_REST_MEMORY;
        }
        x->operand_count = static_cast<uint8_t>(n + 1);
        for (uint32_t k = 0; k < n; k++) {
            int stack;
            x->operands[k + 1] =
                x64_vir_argument_register(f, i->b, k, &stack, callms);
            /* (a record copied to the stack from a slot: the copy reads
               the slot itself) */
            if (x->operands[k + 1] == vir::VIR_REGISTER_NONE &&
                (!x64_vir_stack_object_size(f, i->b, k, callms) ||
                 f->insns[f->extra[i->c + 1 + k]].op == vir::VIR_OP_SLOTADDR))
                x->mem |= 1u << (k + 1);
        }
        const vir::Insn *callee = &f->insns[i->a];
        if (callee->op == vir::VIR_OP_SYMADDR &&
            (CODEGEN_REFERENCE_KIND(callee->a) < CODEGEN_REFERENCE_TLS_LE ||
             CODEGEN_REFERENCE_KIND(callee->a) == CODEGEN_REFERENCE_TLS_GD) &&
            !callee->b && !callee->c)
            x->mem |= 1;
        if (r10) {
            x->clobbered[0] = X64_TEMPORARIES;
        } else {
            x->clobbered[0] = X64_TEMPORARIES & ~(1u << R10);
        }
        x->clobbered[1] = ((1u << 14) - 1) | X64_VIR_HIGH_VECTORS;
        if (callms) { /* a Microsoft callee keeps rsi, rdi and xmm6-xmm15 */
            x->clobbered[0] &= ~((1u << RSI) | (1u << RDI));
            x->clobbered[1] = ((1u << 6) - 1) | X64_VIR_HIGH_VECTORS;
        }
        /* The second return resumes at this call. Keep every live value
		 * recoverable from its own frame slot or by rematerialization. */
        if (target && target->has_returns_twice &&
            virbuild_call_returns_twice(target->context, callee)) {
            x->clobbered[0] = UINT16_MAX;
            x->clobbered[1] = ((1u << 14) - 1) | X64_VIR_HIGH_VECTORS;
        }
        /* (an invoke ends its block: its lowering moves the result, 8.8) */
        if (i->type != vir::VIR_TYPE_VOID && i->type != vir::VIR_TYPE_MULTI &&
            i->op == vir::VIR_OP_CALL) {
            if (vir::register_class(i->type)) {
                x->result = VIR_REGISTER_MAKE(1, 0);
            } else {
                x->result = RAX;
            }
        }
    } else if (i->op == vir::VIR_OP_ASM || i->op == vir::VIR_OP_ASMGOTO) {
        codegen::vir_asm_fixed_get(f, i, x);
    } else if (i->op == vir::VIR_OP_PROJ &&
               f->insns[i->a].op == vir::VIR_OP_ASM) {
        x->result = codegen::vir_asm_output_register(f, &f->insns[i->a], i->b);
    } else if (i->op == vir::VIR_OP_PROJ &&
               f->insns[i->a].op == vir::VIR_OP_LANDINGPAD) {
        if (i->b) {
            x->result = RDX;
        } else {
            x->result = RAX;
        } /* the exception, the selector */
    } else if (i->op == vir::VIR_OP_PROJ) {
        x->result =
            x64_vir_return_register(f->extra[f->insns[i->a].b + 1], i->b);
    } else if (i->op == vir::VIR_OP_RET && f->extra[i->c]) {
        x->operand_count = static_cast<uint8_t>(f->extra[i->c]);
        for (uint32_t j = 0; j < x->operand_count; j++)
            x->operands[j] =
                x64_vir_return_register(f->extra[f->signature + 1], j);
    } else if (i->op == vir::VIR_OP_SDIV || i->op == vir::VIR_OP_UDIV ||
               i->op == vir::VIR_OP_SREM || i->op == vir::VIR_OP_UREM ||
               i->op == vir::VIR_OP_SMULHI || i->op == vir::VIR_OP_UMULHI) {
        x->operand_count = 2;
        x->operands[0] = RAX;
        if (i->op == vir::VIR_OP_SREM || i->op == vir::VIR_OP_UREM ||
            i->op == vir::VIR_OP_SMULHI || i->op == vir::VIR_OP_UMULHI) {
            x->result = RDX;
        } else {
            x->result = RAX;
        }
        x->clobbered[0] = (1u << RAX) | (1u << RDX);
    } else if (i->op == vir::VIR_OP_SHL || i->op == vir::VIR_OP_LSHR ||
               i->op == vir::VIR_OP_ASHR) {
        x->operand_count = 2;
        int64_t k;
        if (x64_vir_value_immediate(f, i->b, &k) && k >= 0 &&
            k < (i->type == vir::VIR_TYPE_I32 ? 32 : 64))
            x->mem = 2;
        else if (!target || !target->bmi2)
            x->operands[1] = RCX;
    }
    int64_t k;
    if (!vir::register_class(i->type) &&
        (i->op == vir::VIR_OP_ADD || i->op == vir::VIR_OP_SUB ||
         i->op == vir::VIR_OP_PTRADD || i->op == vir::VIR_OP_PSUB ||
         i->op == vir::VIR_OP_AND || i->op == vir::VIR_OP_OR ||
         i->op == vir::VIR_OP_XOR || i->op == vir::VIR_OP_MUL ||
         i->op == vir::VIR_OP_ICMP) &&
        x64_vir_value_immediate(f, i->b, &k)) {
        x->operand_count = 2;
        x->mem |= 2;
    }
    /* Prefer the dying first input for x86's destructive operations: the SSE
	 * ones on vectors too, which would else copy through a scratch. */
    if (vir::type_is_vector(i->type) &&
        ((i->op == vir::VIR_OP_X86 &&
          vir::type_is_vector(f->insns[i->a].type)) ||
         i->op == vir::VIR_OP_ADD || i->op == vir::VIR_OP_SUB ||
         i->op == vir::VIR_OP_MUL || i->op == vir::VIR_OP_AND ||
         i->op == vir::VIR_OP_OR || i->op == vir::VIR_OP_XOR))
        x->flags |= vir::VIR_CONSTRAINT_FLAG_TIED;
    switch (i->op) {
    case vir::VIR_OP_CRC32C64:
    case vir::VIR_OP_SUB:
    case vir::VIR_OP_PSUB:
    case vir::VIR_OP_MUL:
    case vir::VIR_OP_AND:
    case vir::VIR_OP_OR:
    case vir::VIR_OP_XOR:
    case vir::VIR_OP_NEG:
    case vir::VIR_OP_NOT:
    case vir::VIR_OP_EXT:
    case vir::VIR_OP_TRUNC:
    case vir::VIR_OP_P2I:
    case vir::VIR_OP_I2P:
    case vir::VIR_OP_FADD:
    case vir::VIR_OP_FSUB:
    case vir::VIR_OP_FMUL:
    case vir::VIR_OP_FDIV:
        x->flags |= vir::VIR_CONSTRAINT_FLAG_TIED;
        break;
    case vir::VIR_OP_SHL:
    case vir::VIR_OP_LSHR:
    case vir::VIR_OP_ASHR:
        /* (shlx and its kin have a destination of their own) */
        if (!target || !target->bmi2 || (x->mem & 2))
            x->flags |= vir::VIR_CONSTRAINT_FLAG_TIED;
        break;
    default:
        break;
    }
}

namespace x64
{
VPRIV uint32_t vir_stack_argument_alignment(const vir::Function *f,
                                            uint32_t sig)
{
    uint32_t ni = VIR_GROUP_KIND(f->extra[sig + 1]) == vir::VIR_GROUP_SRET,
             nf = 0, align = 16;
    for (uint32_t k = 0; k < VIR_SIGNATURE_GROUP_COUNT(f->extra[sig]); k++) {
        uint32_t w0 = f->extra[sig + 3 + 2 * k], w1 = f->extra[sig + 4 + 2 * k];
        uint32_t pieces = VIR_GROUP_PIECE_COUNT(w0), g = 0;
        for (uint32_t j = 0; j < pieces; j++)
            g += VIR_GROUP_CLASS(w0, j) == vir::VIR_CLASS_INT;
        if (VIR_GROUP_KIND(w0) == vir::VIR_GROUP_MEM || ni + g > 6 ||
            nf + pieces - g > 8) {
            uint32_t a = 1u << VIR_GROUP_ALIGN_LOG2(w1);
            if (a > align)
                align = a;
        } else {
            ni += g;
            nf += pieces - g;
        }
    }
    return align;
}

/* the named arguments of the function's signature: general and vector registers taken, and
   the end of the named stack arguments (as x64_vir_argument_register counts them) */
static void vir_named_arguments_count(const vir::Function *f, int *gp, int *fp,
                                      int *stack)
{
    uint32_t sig = f->signature;
    uint32_t ni = VIR_GROUP_KIND(f->extra[sig + 1]) == vir::VIR_GROUP_SRET,
             nf = 0;
    int off = 16;

    for (uint32_t k = 0; k < VIR_SIGNATURE_GROUP_COUNT(f->extra[sig]); k++) {
        uint32_t w0 = f->extra[sig + 3 + 2 * k], w1 = f->extra[sig + 4 + 2 * k];
        uint32_t pieces = VIR_GROUP_PIECE_COUNT(w0), g = 0;
        for (uint32_t j = 0; j < pieces; j++)
            g += VIR_GROUP_CLASS(w0, j) == vir::VIR_CLASS_INT;
        if (VIR_GROUP_KIND(w0) == vir::VIR_GROUP_MEM || ni + g > 6 ||
            nf + pieces - g > 8) {
            int align = 1 << VIR_GROUP_ALIGN_LOG2(w1);
            off = ((off - 16 + align - 1) & -align) + 16;
            off += static_cast<int>((VIR_GROUP_SIZE(w1) + 7) & ~7u);
        } else {
            ni += g;
            nf += pieces - g;
        }
    }
    *gp = static_cast<int>(ni);
    *fp = static_cast<int>(nf);
    *stack = off - 16;
}

/* rdi..r9 past the named ones, then xmm0-xmm7 past them when al says vector registers
   were used (as x64_params) */
VPRIV void vir_variadic_save_area_store(x64_vir_context *L)
{
    codegen_context *e = L->context;
    x64_lowering_context *X = e->x64_context;
    int gp, fp, stack;
    uint32_t skip = virbuild_walk_label_new(e);
    record *j;

    vir_named_arguments_count(L->function, &gp, &fp, &stack);
    X->general_register_arguments = gp, X->float_register_arguments = fp;
    X->stack_argument_bytes = stack;
    X->variadic_save_slot = virbuild_walk_slot_permanent(e, 48 + 128, 16);
    for (int k = gp; k < 6; k++) {
        codegen_lvalue d = x64_fr(X->variadic_save_slot + 8 * k);

        x64_record_emit_memory(e, X64_OP_ST, 8, x64_argument_register(k), &d,
                               false);
    }
    x64_record_emit_three_registers(e, X64_OP_TEST, 1, X64_REGISTER_NONE, RAX,
                                    X64_REGISTER_NONE);
    j = x64_record_emit(e, X64_OP_JCC);
    j->condition = X64_CONDITION_E;
    j->label = skip;
    for (int k = fp; k < 8; k++) {
        codegen_lvalue d = x64_fr(X->variadic_save_slot + 48 + 16 * k);

        x64_record_emit_memory(e, X64_OP_ST, 16, XMM0 + k, &d, false);
    }
    x64_label(e, skip);
}

/* the va_list at ap: gp_offset, fp_offset, overflow_arg_area, reg_save_area (as x64_va_start) */
VPRIV void vir_va_start_lower(x64_vir_context *L, int ap)
{
    codegen_context *e = L->context;
    x64_lowering_context *X = e->x64_context;
    int t = L->general_temporary;
    auto field = [&](int64_t offset) {
        return VCC_LITERAL(codegen_lvalue, .kind = CODEGEN_LVALUE_REGISTER,
                           .register_number = static_cast<uint8_t>(ap),
                           .offset = offset);
    };
    codegen_lvalue gpo = field(0), fpo = field(4), ov = field(8),
                   rs = field(16);
    codegen_lvalue sa = x64_fr(X->variadic_save_slot),
                   oa = x64_fr(16 + X->stack_argument_bytes);

    x64_record_emit_move_immediate(e, t, 8 * X->general_register_arguments);
    x64_record_emit_memory(e, X64_OP_ST, 4, t, &gpo, false);
    x64_record_emit_move_immediate(e, t, 48 + 16 * X->float_register_arguments);
    x64_record_emit_memory(e, X64_OP_ST, 4, t, &fpo, false);
    x64_record_emit_memory(e, X64_OP_LEA, 8, t, &oa, false);
    x64_record_emit_memory(e, X64_OP_ST, 8, t, &ov, false);
    x64_record_emit_memory(e, X64_OP_LEA, 8, t, &sa, false);
    x64_record_emit_memory(e, X64_OP_ST, 8, t, &rs, false);
}
} // namespace x64

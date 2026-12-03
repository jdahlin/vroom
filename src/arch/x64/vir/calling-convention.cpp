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
    if (sret && !word)
        return RDI;
    uint32_t g = word - sret;
    if (ms) {
        bool fp =
            VIR_GROUP_CLASS(f->extra[sig + 3 + 2 * g], 0) != vir::VIR_CLASS_INT;
        *stack = 16 + 8 * static_cast<int>(g);
        if (g >= 4) {
            return vir::VIR_REGISTER_NONE;
        } else if (fp) {
            return VIR_REGISTER_MAKE(1, g);
        } else {
            return static_cast<uint8_t>(x64w_argreg(static_cast<int>(g)));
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
            off = (off + align - 1) & -align;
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
                                         uint32_t word)
{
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
    if (fp) {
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
        x->operand_count = static_cast<uint8_t>(
            n +
            1); /* below VIR_REGISTER_CONSTRAINT_MAX: x64_too_many_call_arguments */
        for (uint32_t k = 0; k < n; k++) {
            int stack;
            x->operands[k + 1] =
                x64_vir_argument_register(f, i->b, k, &stack, ms);
            if (x->operands[k + 1] == vir::VIR_REGISTER_NONE &&
                !x64_vir_stack_object_size(f, i->b, k))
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
        if (ms) { /* a Microsoft callee keeps rsi, rdi and xmm6-xmm15 */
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

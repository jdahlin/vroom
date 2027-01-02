/* arm64 lowering of VIR: addresses, loads and stores. */
module;

#include <algorithm>
#include <array>
#include <stdint.h>
#include "common/literal.h"

module codegen;

import :internal;
import :a64_lowering;

extern "C++" {

namespace codegen
{

/* the record just made is a volatile access, if it is one */
static void a64_vir_access_volatile_mark(CodegenContext *e, bool is_volatile)
{
    if (is_volatile && e->is_reachable && e->record_count)
        e->records[e->record_count - 1].shift = A64_ACCESS_VOLATILE;
}

/* load or store at operand 0's address: lv for the symbol or frame cases, else base register */
CodegenLvalue a64_vir_address_get(A64VirContext *context, uint32_t w, int t)
{
    CodegenLvalue l = {.kind = 0};
    uint32_t v = context->operand_values[0];

    if (context->operand_registers[0] == vir::VirRegisterNone &&
        a64_vir_value_is_constant(context->function, v) &&
        context->function->insns[v].op == vir::Op::Slotaddr) {
        l.kind = CodegenLvalueFrame;
        l.offset = context->slot_offsets[context->function->insns[v].a] +
                   a64_vir_constant_bits(&context->function->insns[v]);
        return l;
    }
    if (context->operand_registers[0] == vir::VirRegisterNone &&
        a64_vir_value_is_constant(context->function, v) &&
        context->function->insns[v].op == vir::Op::Symaddr) {
        l.kind = CodegenLvalueSymbol;
        l.reference = context->function->insns[v].a;
        l.offset = a64_vir_constant_bits(&context->function->insns[v]);
        l.align = 1u << vir::insn_align_log2(w);
        return l;
    }
    l.kind = CodegenLvalueRegister;
    if (context->pointer_value && context->pointer_value == v) {
        l.register_number = static_cast<uint8_t>(context->pointer_base);
        l.offset = context->pointer_offset;
        context->pointer_value = 0;
        return l;
    }
    l.register_number =
        static_cast<uint8_t>(a64_vir_operand_general_register(context, 0, t));
    return l;
}

/* v register v loaded from or stored to the address l, or the index folded in front (1 << w bytes) */
static void a64_vir_float_access(A64VirContext *context, bool load,
                                 bool is_folded, int w, int v,
                                 const CodegenLvalue &l, bool is_volatile)
{
    CodegenContext *e = context->context;

    if (is_folded) { /* ldr and str s, d or q, [x, index] */
        static constexpr std::array<uint32_t, 3> words = {
            0xbc200800u, 0xfc200800u, 0x3ca00800u};
        a64_record_emit_word(
            e, words[static_cast<unsigned>(w) - 2] |
                   static_cast<unsigned>(load) << 22 |
                   static_cast<unsigned>(context->index_register) << 16 |
                   static_cast<unsigned>(context->index_extension) << 13 |
                   static_cast<unsigned>(context->index_shift != 0) << 12 |
                   static_cast<unsigned>(context->index_base) << 5 |
                   static_cast<unsigned>(v));
        context->index_value = 0;
        return;
    }
    int base = l.register_number;
    int64_t offset = l.offset;
    if (l.kind == CodegenLvalueFrame) {
        base = A64RegisterFrame;
    } else if (l.kind == CodegenLvalueSymbol) {
        a64_reference_address_emit(e, RX16, l.reference, l.offset);
        base = RX16;
        offset = 0;
    }
    int opcode = A64OpStf;
    if (load)
        opcode = A64OpLdf;
    /* (a volatile slot is no slot to the record clean-up) */
    e->volatile_untag_depth += is_volatile;
    a64_record_emit_memory(e, opcode, w, 0, v, base, offset);
    a64_vir_access_volatile_mark(e, is_volatile);
    e->volatile_untag_depth -= is_volatile;
}

void a64_vir_load_lower(A64VirContext *context, uint32_t i, const vir::Insn *in,
                        uint8_t res)
{
    CodegenContext *e = context->context;
    const int w = a64_vir_access_size_log2(context->function, in);
    const bool is_volatile = in->flags & vir::VirInsnFlagVol;
    const bool is_folded = context->index_value &&
                           context->index_value == context->operand_values[0];

    if (vir::register_class(in->type)) {
        /* (a result nobody reads: v31, never allocated) */
        int v = 31;
        if (res != vir::VirRegisterNone)
            v = a64_vir_vector_register(res);
        CodegenLvalue address{};
        if (!is_folded)
            address = a64_vir_address_get(context, in->flags, RX16);
        a64_vir_float_access(context, true, is_folded, w, v, address,
                             is_volatile);
        return;
    }
    int ext = 0;
    if (w == 3 || !(in->flags & vir::VirInsnFlagMs)) {
        ext = 0;
    } else if (in->type == vir::Type::I32 || context->low32[i]) {
        if (w == 2) {
            ext = 0;
        } else {
            ext = 2;
        }
    } else {
        ext = 1;
    }
    int rd = 0;
    if (res == vir::VirRegisterNone) {
        rd = RX16;
    } else {
        rd = a64_vir_general_register(res);
    }
    CodegenLvalue l{};

    if (is_folded) {
        A64Record *x = a64_record_emit(e, A64OpLdx);

        x->size = static_cast<uint8_t>(w),
        x->condition = static_cast<uint8_t>(ext),
        x->rd = static_cast<uint8_t>(rd),
        x->rn = static_cast<uint8_t>(context->index_base);
        x->rm = static_cast<uint8_t>(context->index_register),
        x->ra = context->index_extension, x->shift = context->index_shift;
        context->index_value = 0;
        return;
    }
    l = a64_vir_address_get(context, in->flags, RX16);
    e->volatile_untag_depth +=
        (in->flags & vir::VirInsnFlagVol) !=
        0; /* (a volatile slot is no slot to the record clean-up) */
    if (l.kind == CodegenLvalueSymbol && ext != 2) {
        a64_lvalue_load(e, rd, &l, 1 << w, ext);
    } else if (l.kind == CodegenLvalueSymbol) {
        a64_reference_address_emit(e, RX16, l.reference, l.offset);
        a64_record_emit_memory(e, A64OpLd, w, ext, rd, RX16, 0);
    } else {
        int base = 0;
        if (l.kind == CodegenLvalueFrame) {
            base = A64RegisterFrame;
        } else {
            base = static_cast<int>(l.register_number);
        }
        a64_record_emit_memory(e, A64OpLd, w, ext, rd, base, l.offset);
        a64_vir_access_volatile_mark(e, is_volatile);
    }
    e->volatile_untag_depth -= (in->flags & vir::VirInsnFlagVol) != 0;
}

void a64_vir_store_lower(A64VirContext *context, const vir::Insn *in)
{
    CodegenContext *e = context->context;
    const int w = a64_vir_access_size_log2(context->function, in);
    const bool is_volatile = in->flags & vir::VirInsnFlagVol;
    uint32_t v = context->operand_values[1];
    bool xa = context->index_value &&
              context->index_value == context->operand_values[0];
    CodegenLvalue l =
        xa ? VCC_LITERAL(CodegenLvalue, .kind = CodegenLvalueRegister,
                         .register_number = (uint8_t)context->index_base)
           : a64_vir_address_get(context, in->flags, RX16);
    int base_t = l.kind == CodegenLvalueSymbol ||
                 (l.kind == CodegenLvalueRegister &&
                  l.register_number == RX16); /* the address needs x16 */
    int rs = 0;

    if (context->operand_registers[1] != vir::VirRegisterNone &&
        a64_vir_register_is_float(context->operand_registers[1])) {
        a64_vir_float_access(
            context, false, xa, w,
            a64_vir_vector_register(context->operand_registers[1]), l,
            is_volatile);
        return;
    }
    if (context->operand_registers[1] == vir::VirRegisterNone &&
        a64_vir_value_is_zero(context->function, v))
        rs = Zr;
    else {
        int selected = 0;
        if (base_t) {
            selected = RX17;
        } else {
            selected = RX16;
        }
        rs = a64_vir_operand_general_register(context, 1, selected);
    }
    if (xa) {
        A64Record *x = a64_record_emit(e, A64OpStx);

        x->size = static_cast<uint8_t>(w), x->rd = static_cast<uint8_t>(rs),
        x->rn = static_cast<uint8_t>(context->index_base),
        x->rm = static_cast<uint8_t>(context->index_register);
        x->ra = context->index_extension, x->shift = context->index_shift;
        context->index_value = 0;
    } else if (l.kind == CodegenLvalueSymbol) {
        a64_lvalue_store(e, rs, &l, 0, 1 << w);
    } else {
        e->volatile_untag_depth += (in->flags & vir::VirInsnFlagVol) != 0;
        int base = 0;
        if (l.kind == CodegenLvalueFrame) {
            base = A64RegisterFrame;
        } else {
            base = static_cast<int>(l.register_number);
        }
        a64_record_emit_memory(e, A64OpSt, w, 0, rs, base, l.offset);
        a64_vir_access_volatile_mark(e, is_volatile);
        e->volatile_untag_depth -= (in->flags & vir::VirInsnFlagVol) != 0;
    }
}

/* an address operand of memcpy/memset: base register and offset */
static int a64_vir_memory_block_address_get(A64VirContext *context, uint32_t k,
                                            int t, int64_t *off)
{
    uint32_t v = context->operand_values[k];

    *off = 0;
    if (context->operand_registers[k] == vir::VirRegisterNone &&
        a64_vir_value_is_constant(context->function, v) &&
        context->function->insns[v].op == vir::Op::Slotaddr) {
        *off = context->slot_offsets[context->function->insns[v].a] +
               a64_vir_constant_bits(&context->function->insns[v]);
        return A64RegisterFrame;
    }
    return a64_vir_operand_general_register(context, k, t);
}

void a64_vir_memory_block_lower(A64VirContext *context, const vir::Insn *in)
{
    CodegenContext *e = context->context;
    auto n = static_cast<uint64_t>(
        a64_vir_constant_bits(&context->function->insns[in->c]));

    if (a64_vir_insn_is_big_memory(context->function, in)) {
        e->has_calls = true;
        a64_record_emit(e, A64OpBl)->reference =
            fixed_reference(in->op == vir::Op::Memcpy ? CodegenLibraryMemcpy
                                                      : CodegenLibraryMemset);
        return;
    }
    if (in->op == vir::Op::Memset &&
        !a64_vir_value_is_constant(context->function, in->b))
        a64_vir_fail(context,
                     virbuild_failure(VirbuildFailureMemsetNonzeroByte));
    {
        int64_t doff = 0, soff = 0;
        int d = a64_vir_memory_block_address_get(context, 0, RX17, &doff),
            s = in->op == vir::Op::Memcpy
                    ? a64_vir_memory_block_address_get(context, 1, RX16, &soff)
                    : Zr;

        if (d == RX17 || s == RX16)
            a64_vir_fail(
                context,
                virbuild_failure(VirbuildFailureMemcpyAddressWithoutRegister));
        /* (the byte in all eight of a register) */
        int filled = Zr;
        if (in->op == vir::Op::Memset) {
            const auto byte = static_cast<uint8_t>(
                a64_vir_constant_bits(&context->function->insns[in->b]));
            if (byte) {
                filled = RX16;
                a64_record_emit_move_immediate(
                    e, 1, RX16,
                    static_cast<int64_t>(byte * 0x0101010101010101ull));
            }
        }
        /* 32 bytes at a time through v30 (which a copy of as many clobbers) and v31 */
        const cc::Options *options = e->unit->options;
        uint64_t o = 0;
        if (!options->general_regs_only && !options->strict_align &&
            n >= (in->op == vir::Op::Memcpy ? 16u : 64u)) {
            if (in->op == vir::Op::Memset && filled == Zr)
                a64_record_emit_word(e, 0x6f00e400u | 31); /* movi v31.2d, #0 */
            else if (in->op == vir::Op::Memset)
                a64_record_emit_word(e, 0x4e080c00u | 16 << 5 |
                                            31); /* dup v31.2d, x16 */
            while (n - o >= 16) {
                const uint64_t count = std::min<uint64_t>((n - o) / 16, 2);
                for (uint64_t q = 0; q < count && in->op == vir::Op::Memcpy;
                     q++)
                    a64_record_emit_memory(
                        e, A64OpLdf, 4, 0, 31 - static_cast<int>(q), s,
                        soff + static_cast<int64_t>(o + 16 * q));
                for (uint64_t q = 0; q < count; q++) {
                    int v = 31;
                    if (in->op == vir::Op::Memcpy)
                        v -= static_cast<int>(q);
                    a64_record_emit_memory(
                        e, A64OpStf, 4, 0, v, d,
                        doff + static_cast<int64_t>(o + 16 * q));
                }
                o += 16 * count;
            }
        }
        while (o < n) {
            uint64_t k = 0;
            if (n - o >= 8) {
                k = 8;
            } else if (n - o >= 4) {
                k = 4;
            } else if (n - o >= 2) {
                k = 2;
            } else {
                k = 1;
            }

            if (in->op == vir::Op::Memcpy) {
                a64_record_emit_memory(e, A64OpLd, a64_size_log2(k), 0, RX16, s,
                                       soff + static_cast<int64_t>(o));
                a64_record_emit_memory(e, A64OpSt, a64_size_log2(k), 0, RX16, d,
                                       doff + static_cast<int64_t>(o));
            } else {
                a64_record_emit_memory(e, A64OpSt, a64_size_log2(k), 0, filled,
                                       d, doff + static_cast<int64_t>(o));
            }
            o += k;
        }
    }
}
} // namespace codegen

} // extern "C++"

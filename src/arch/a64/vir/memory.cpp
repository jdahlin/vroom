/* arm64 lowering of VIR: addresses, loads and stores. */

#include "common/literal.h"
#include "lowering-internal.h"

/* load or store at operand 0's address: lv for the symbol or frame cases, else base register */
VPRIV codegen_lvalue a64_vir_address_get(a64_vir_context *L, uint32_t w, int t)
{
    codegen_lvalue l = {0};
    uint32_t v = L->operand_values[0];

    if (L->operand_registers[0] == vir::VIR_REGISTER_NONE &&
        a64_vir_value_is_constant(L->function, v) &&
        L->function->insns[v].op == vir::VIR_OP_SLOTADDR) {
        l.kind = CODEGEN_LVALUE_FRAME;
        l.offset = L->slot_offsets[L->function->insns[v].a] +
                   a64_vir_constant_bits(&L->function->insns[v]);
        return l;
    }
    if (L->operand_registers[0] == vir::VIR_REGISTER_NONE &&
        a64_vir_value_is_constant(L->function, v) &&
        L->function->insns[v].op == vir::VIR_OP_SYMADDR) {
        l.kind = CODEGEN_LVALUE_SYMBOL;
        l.reference = L->function->insns[v].a;
        l.offset = a64_vir_constant_bits(&L->function->insns[v]);
        l.align = 1u << VIR_INSN_FLAG_ALIGN_LOG2(w);
        return l;
    }
    l.kind = CODEGEN_LVALUE_REGISTER;
    if (L->pointer_value && L->pointer_value == v) {
        l.register_number = static_cast<uint8_t>(L->pointer_base);
        l.offset = L->pointer_offset;
        L->pointer_value = 0;
        return l;
    }
    l.register_number =
        static_cast<uint8_t>(a64_vir_operand_general_register(L, 0, t));
    return l;
}

/* a float register loaded from or stored to [base, #off] without a general register in between;
 * false when the offset has no such form */
static bool a64_vir_float_memory_access(a64_vir_context *L, bool load, bool d,
                                        int v, int base, int64_t off)
{
    int sz;
    if (d) {
        sz = 8;
    } else {
        sz = 4;
    }

    if (base > 30 && base != SP)
        return false;
    if (base == SP)
        base = 31;
    if (off >= 0 && off % sz == 0 && off / sz < 4096)
        a64_record_emit_word(L->context, (load ? 0xbd400000u : 0xbd000000u) |
                                             static_cast<unsigned>(d) << 30 |
                                             static_cast<unsigned>(off / sz)
                                                 << 10 |
                                             static_cast<unsigned>(base) << 5 |
                                             static_cast<unsigned>(v));
    else if (off >= -256 && off <= 255)
        a64_record_emit_word(L->context,
                             (load ? 0xbc400000u : 0xbc000000u) |
                                 static_cast<unsigned>(d) << 30 |
                                 (static_cast<unsigned>(off) & 0x1ffu) << 12 |
                                 static_cast<unsigned>(base) << 5 |
                                 static_cast<unsigned>(v));
    else
        return false;
    return true;
}

VPRIV void a64_vir_load_lower(a64_vir_context *L, uint32_t i,
                              const vir::Insn *in, uint8_t res)
{
    codegen_context *e = L->context;
    int w = VIR_INSN_FLAG_WIDTH_LOG2(in->flags),
        fl = in->type == vir::VIR_TYPE_F32 || in->type == vir::VIR_TYPE_F64;
    int ext;
    if (fl || w == 3 || !(in->flags & vir::VIR_INSN_FLAG_MS)) {
        ext = 0;
    } else if (in->type == vir::VIR_TYPE_I32 || L->low32[i]) {
        if (w == 2) {
            ext = 0;
        } else {
            ext = 2;
        }
    } else {
        ext = 1;
    }
    int rd;
    if (fl || res == vir::VIR_REGISTER_NONE) {
        rd = R_X16;
    } else {
        rd = a64_vir_general_register(res);
    }
    codegen_lvalue l;

    if (L->index_value && L->index_value == L->operand_values[0] && fl &&
        res != vir::VIR_REGISTER_NONE &&
        !(in->flags & vir::VIR_INSN_FLAG_VOL)) {
        a64_record_emit_word(
            e, 0xbc600800u | static_cast<unsigned>(w == 3) << 30 |
                   static_cast<unsigned>(L->index_register) << 16 |
                   static_cast<unsigned>(L->index_extension) << 13 |
                   static_cast<unsigned>(L->index_shift != 0) << 12 |
                   static_cast<unsigned>(L->index_base) << 5 |
                   static_cast<unsigned>(
                       a64_vir_vector_register(res))); /* ldr s/d, [x, index] */
        L->index_value = 0;
        return;
    }
    if (L->index_value && L->index_value == L->operand_values[0]) {
        a64_record *x = a64_record_emit(e, A64_OP_LDX);

        x->size = static_cast<uint8_t>(w),
        x->condition = static_cast<uint8_t>(ext),
        x->rd = static_cast<uint8_t>(rd),
        x->rn = static_cast<uint8_t>(L->index_base);
        x->rm = static_cast<uint8_t>(L->index_register),
        x->ra = L->index_extension, x->shift = L->index_shift;
        L->index_value = 0;
        if (fl && res != vir::VIR_REGISTER_NONE)
            a64_record_emit_word(e, a64_word_fmov_to_vector(
                                        in->type == vir::VIR_TYPE_F64,
                                        a64_vir_vector_register(res), R_X16));
        return;
    }
    l = a64_vir_address_get(L, in->flags, R_X16);
    if (fl && res != vir::VIR_REGISTER_NONE &&
        !(in->flags & vir::VIR_INSN_FLAG_VOL) &&
        l.kind == CODEGEN_LVALUE_REGISTER &&
        a64_vir_float_memory_access(L, true, w == 3,
                                    a64_vir_vector_register(res),
                                    l.register_number, l.offset))
        return; /* (straight into the v register) */
    e->volatile_untag_depth +=
        (in->flags & vir::VIR_INSN_FLAG_VOL) !=
        0; /* (a volatile slot is no slot to the record clean-up) */
    if (l.kind == CODEGEN_LVALUE_SYMBOL && ext != 2) {
        a64_lvalue_load(e, rd, &l, 1 << w, ext);
    } else if (l.kind == CODEGEN_LVALUE_SYMBOL) {
        a64_reference_address_emit(e, R_X16, l.reference, l.offset);
        a64_record_emit_memory(e, A64_OP_LD, w, ext, rd, R_X16, 0);
    } else if (
        fl) { /* straight into the FP register (a result nobody reads: v31, never allocated) */
        a64_record_emit_memory(
            e, A64_OP_LDF, w, 0,
            res == vir::VIR_REGISTER_NONE ? 31 : a64_vir_vector_register(res),
            l.kind == CODEGEN_LVALUE_FRAME ? A64_REGISTER_FRAME
                                           : l.register_number,
            l.offset);
        e->volatile_untag_depth -= (in->flags & vir::VIR_INSN_FLAG_VOL) != 0;
        return;
    } else {
        int base;
        if (l.kind == CODEGEN_LVALUE_FRAME) {
            base = A64_REGISTER_FRAME;
        } else {
            base = static_cast<int>(l.register_number);
        }
        a64_record_emit_memory(e, A64_OP_LD, w, ext, rd, base, l.offset);
        if ((in->flags & vir::VIR_INSN_FLAG_VOL) &&
            l.kind != CODEGEN_LVALUE_FRAME && e->is_reachable &&
            e->records[e->record_count - 1].opcode == A64_OP_LD)
            e->records[e->record_count - 1].ra =
                A64_LOAD_VOLATILE; /* (not merged with its neighbours: opt.c's fold) */
    }
    e->volatile_untag_depth -= (in->flags & vir::VIR_INSN_FLAG_VOL) != 0;
    if (fl && res != vir::VIR_REGISTER_NONE)
        a64_record_emit_word(
            e, a64_word_fmov_to_vector(in->type == vir::VIR_TYPE_F64,
                                       a64_vir_vector_register(res), R_X16));
}

VPRIV void a64_vir_store_lower(a64_vir_context *L, const vir::Insn *in)
{
    codegen_context *e = L->context;
    int w = VIR_INSN_FLAG_WIDTH_LOG2(in->flags);
    uint32_t v = L->operand_values[1];
    bool xa = L->index_value && L->index_value == L->operand_values[0];
    codegen_lvalue l =
        xa ? VCC_LITERAL(codegen_lvalue, .kind = CODEGEN_LVALUE_REGISTER,
                         .register_number = (uint8_t)L->index_base)
           : a64_vir_address_get(L, in->flags, R_X16);
    int base_t = l.kind == CODEGEN_LVALUE_SYMBOL ||
                 (l.kind == CODEGEN_LVALUE_REGISTER &&
                  l.register_number == R_X16); /* the address needs x16 */
    int rs;

    if (L->operand_registers[1] != vir::VIR_REGISTER_NONE &&
        a64_vir_register_is_float(L->operand_registers[1]) &&
        !(in->flags &
          vir::VIR_INSN_FLAG_VOL)) { /* straight from the v register */
        if (xa) {
            a64_record_emit_word(
                e, 0xbc200800u | static_cast<unsigned>(w == 3) << 30 |
                       static_cast<unsigned>(L->index_register) << 16 |
                       static_cast<unsigned>(L->index_extension) << 13 |
                       static_cast<unsigned>(L->index_shift != 0) << 12 |
                       static_cast<unsigned>(L->index_base) << 5 |
                       static_cast<unsigned>(
                           a64_vir_vector_register(L->operand_registers[1])));
            L->index_value = 0;
            return;
        }
        if (l.kind == CODEGEN_LVALUE_REGISTER &&
            a64_vir_float_memory_access(
                L, false, w == 3,
                a64_vir_vector_register(L->operand_registers[1]),
                l.register_number, l.offset))
            return;
    }
    if (!xa && l.kind != CODEGEN_LVALUE_SYMBOL &&
        L->operand_registers[1] != vir::VIR_REGISTER_NONE &&
        a64_vir_register_is_float(
            L->operand_registers
                [1])) { /* ... a frame slot, a volatile one, a far offset: the record */
        e->volatile_untag_depth += (in->flags & vir::VIR_INSN_FLAG_VOL) != 0;
        a64_record_emit_memory(e, A64_OP_STF, w, 0,
                               a64_vir_vector_register(L->operand_registers[1]),
                               l.kind == CODEGEN_LVALUE_FRAME
                                   ? A64_REGISTER_FRAME
                                   : l.register_number,
                               l.offset);
        e->volatile_untag_depth -= (in->flags & vir::VIR_INSN_FLAG_VOL) != 0;
        return;
    }
    if (L->operand_registers[1] == vir::VIR_REGISTER_NONE &&
        a64_vir_value_is_zero(L->function, v))
        rs = ZR;
    else if (L->operand_registers[1] != vir::VIR_REGISTER_NONE &&
             a64_vir_register_is_float(L->operand_registers[1])) {
        if (base_t) {
            rs = R_X17;
        } else {
            rs = R_X16;
        }
        a64_record_emit_word(
            e,
            a64_word_fmov_from_vector(
                w == 3, rs, a64_vir_vector_register(L->operand_registers[1])));
    } else {
        int selected;
        if (base_t) {
            selected = R_X17;
        } else {
            selected = R_X16;
        }
        rs = a64_vir_operand_general_register(L, 1, selected);
    }
    if (xa) {
        a64_record *x = a64_record_emit(e, A64_OP_STX);

        x->size = static_cast<uint8_t>(w), x->rd = static_cast<uint8_t>(rs),
        x->rn = static_cast<uint8_t>(L->index_base),
        x->rm = static_cast<uint8_t>(L->index_register);
        x->ra = L->index_extension, x->shift = L->index_shift;
        L->index_value = 0;
    } else if (l.kind == CODEGEN_LVALUE_SYMBOL) {
        a64_lvalue_store(e, rs, &l, 0, 1 << w);
    } else {
        e->volatile_untag_depth += (in->flags & vir::VIR_INSN_FLAG_VOL) != 0;
        int base;
        if (l.kind == CODEGEN_LVALUE_FRAME) {
            base = A64_REGISTER_FRAME;
        } else {
            base = static_cast<int>(l.register_number);
        }
        a64_record_emit_memory(e, A64_OP_ST, w, 0, rs, base, l.offset);
        e->volatile_untag_depth -= (in->flags & vir::VIR_INSN_FLAG_VOL) != 0;
    }
}

/* an address operand of memcpy/memset: base register and offset */
static int a64_vir_memory_block_address_get(a64_vir_context *L, uint32_t k,
                                            int t, int64_t *off)
{
    uint32_t v = L->operand_values[k];

    *off = 0;
    if (L->operand_registers[k] == vir::VIR_REGISTER_NONE &&
        a64_vir_value_is_constant(L->function, v) &&
        L->function->insns[v].op == vir::VIR_OP_SLOTADDR) {
        *off = L->slot_offsets[L->function->insns[v].a] +
               a64_vir_constant_bits(&L->function->insns[v]);
        return A64_REGISTER_FRAME;
    }
    return a64_vir_operand_general_register(L, k, t);
}

VPRIV void a64_vir_memory_block_lower(a64_vir_context *L, const vir::Insn *in)
{
    codegen_context *e = L->context;
    uint64_t n = static_cast<uint64_t>(
        a64_vir_constant_bits(&L->function->insns[in->c]));

    if (a64_vir_insn_is_big_memory(L->function, in)) {
        e->has_calls = true;
        a64_record_emit(e, A64_OP_BL)->reference = CODEGEN_FIXED_REFERENCE(
            in->op == vir::VIR_OP_MEMCPY ? CODEGEN_LIBRARY_MEMCPY
                                         : CODEGEN_LIBRARY_MEMSET);
        return;
    }
    if (in->op == vir::VIR_OP_MEMSET &&
        !a64_vir_value_is_zero(L->function, in->b))
        a64_vir_fail(L, VIRBUILD_FAILURE(memset_nonzero_byte));
    {
        int64_t doff, soff = 0;
        int d = a64_vir_memory_block_address_get(L, 0, R_X17, &doff),
            s = in->op == vir::VIR_OP_MEMCPY
                    ? a64_vir_memory_block_address_get(L, 1, R_X16, &soff)
                    : ZR;

        if (d == R_X17 || s == R_X16)
            a64_vir_fail(L, VIRBUILD_FAILURE(memcpy_address_without_register));
        for (uint64_t o = 0; o < n;) {
            uint64_t k;
            if (n - o >= 8) {
                k = 8;
            } else if (n - o >= 4) {
                k = 4;
            } else if (n - o >= 2) {
                k = 2;
            } else {
                k = 1;
            }

            if (in->op == vir::VIR_OP_MEMCPY) {
                a64_record_emit_memory(e, A64_OP_LD, a64_size_log2(k), 0, R_X16,
                                       s, soff + static_cast<int64_t>(o));
                a64_record_emit_memory(e, A64_OP_ST, a64_size_log2(k), 0, R_X16,
                                       d, doff + static_cast<int64_t>(o));
            } else {
                a64_record_emit_memory(e, A64_OP_ST, a64_size_log2(k), 0, ZR, d,
                                       doff + static_cast<int64_t>(o));
            }
            o += k;
        }
    }
}

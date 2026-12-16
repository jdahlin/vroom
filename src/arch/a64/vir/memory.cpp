/* arm64 lowering of VIR: addresses, loads and stores. */

#include "common/literal.h"
#include "lowering-internal.h"
namespace codegen
{

/* load or store at operand 0's address: lv for the symbol or frame cases, else base register */
VPRIV CodegenLvalue a64_vir_address_get(A64VirContext *L, uint32_t w, int t)
{
    CodegenLvalue l = {.kind = 0};
    uint32_t v = L->operand_values[0];

    if (L->operand_registers[0] == vir::VirRegisterNone &&
        a64_vir_value_is_constant(L->function, v) &&
        L->function->insns[v].op == vir::Op::Slotaddr) {
        l.kind = CodegenLvalueFrame;
        l.offset = L->slot_offsets[L->function->insns[v].a] +
                   a64_vir_constant_bits(&L->function->insns[v]);
        return l;
    }
    if (L->operand_registers[0] == vir::VirRegisterNone &&
        a64_vir_value_is_constant(L->function, v) &&
        L->function->insns[v].op == vir::Op::Symaddr) {
        l.kind = CodegenLvalueSymbol;
        l.reference = L->function->insns[v].a;
        l.offset = a64_vir_constant_bits(&L->function->insns[v]);
        l.align = 1u << VIR_INSN_FLAG_ALIGN_LOG2(w);
        return l;
    }
    l.kind = CodegenLvalueRegister;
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
static bool a64_vir_float_memory_access(A64VirContext *L, bool load, bool d,
                                        int v, int base, int64_t off)
{
    int sz = 0;
    if (d) {
        sz = 8;
    } else {
        sz = 4;
    }

    if (base > 30 && base != Sp)
        return false;
    if (base == Sp)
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

VPRIV void a64_vir_load_lower(A64VirContext *L, uint32_t i, const vir::Insn *in,
                              uint8_t res)
{
    CodegenContext *e = L->context;
    int w = VIR_INSN_FLAG_WIDTH_LOG2(in->flags),
        fl = in->type == vir::Type::F32 || in->type == vir::Type::F64;
    int ext = 0;
    if (fl || w == 3 || !(in->flags & vir::VirInsnFlagMs)) {
        ext = 0;
    } else if (in->type == vir::Type::I32 || L->low32[i]) {
        if (w == 2) {
            ext = 0;
        } else {
            ext = 2;
        }
    } else {
        ext = 1;
    }
    int rd = 0;
    if (fl || res == vir::VirRegisterNone) {
        rd = RX16;
    } else {
        rd = a64_vir_general_register(res);
    }
    CodegenLvalue l;

    if (L->index_value && L->index_value == L->operand_values[0] && fl &&
        res != vir::VirRegisterNone && !(in->flags & vir::VirInsnFlagVol)) {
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
        A64Record *x = a64_record_emit(e, A64OpLdx);

        x->size = static_cast<uint8_t>(w),
        x->condition = static_cast<uint8_t>(ext),
        x->rd = static_cast<uint8_t>(rd),
        x->rn = static_cast<uint8_t>(L->index_base);
        x->rm = static_cast<uint8_t>(L->index_register),
        x->ra = L->index_extension, x->shift = L->index_shift;
        L->index_value = 0;
        if (fl && res != vir::VirRegisterNone)
            a64_record_emit_word(
                e, a64_word_fmov_to_vector(in->type == vir::Type::F64,
                                           a64_vir_vector_register(res), RX16));
        return;
    }
    l = a64_vir_address_get(L, in->flags, RX16);
    if (fl && res != vir::VirRegisterNone &&
        !(in->flags & vir::VirInsnFlagVol) && l.kind == CodegenLvalueRegister &&
        a64_vir_float_memory_access(L, true, w == 3,
                                    a64_vir_vector_register(res),
                                    l.register_number, l.offset))
        return; /* (straight into the v register) */
    e->volatile_untag_depth +=
        (in->flags & vir::VirInsnFlagVol) !=
        0; /* (a volatile slot is no slot to the record clean-up) */
    if (l.kind == CodegenLvalueSymbol && ext != 2) {
        a64_lvalue_load(e, rd, &l, 1 << w, ext);
    } else if (l.kind == CodegenLvalueSymbol) {
        a64_reference_address_emit(e, RX16, l.reference, l.offset);
        a64_record_emit_memory(e, A64OpLd, w, ext, rd, RX16, 0);
    } else if (
        fl) { /* straight into the FP register (a result nobody reads: v31, never allocated) */
        a64_record_emit_memory(
            e, A64OpLdf, w, 0,
            res == vir::VirRegisterNone ? 31 : a64_vir_vector_register(res),
            l.kind == CodegenLvalueFrame ? static_cast<int>(A64RegisterFrame)
                                         : l.register_number,
            l.offset);
        e->volatile_untag_depth -= (in->flags & vir::VirInsnFlagVol) != 0;
        return;
    } else {
        int base = 0;
        if (l.kind == CodegenLvalueFrame) {
            base = A64RegisterFrame;
        } else {
            base = static_cast<int>(l.register_number);
        }
        a64_record_emit_memory(e, A64OpLd, w, ext, rd, base, l.offset);
        if ((in->flags & vir::VirInsnFlagVol) && l.kind != CodegenLvalueFrame &&
            e->is_reachable &&
            e->records[e->record_count - 1].opcode == A64OpLd)
            e->records[e->record_count - 1].ra =
                A64_LOAD_VOLATILE; /* (not merged with its neighbours: opt.c's fold) */
    }
    e->volatile_untag_depth -= (in->flags & vir::VirInsnFlagVol) != 0;
    if (fl && res != vir::VirRegisterNone)
        a64_record_emit_word(
            e, a64_word_fmov_to_vector(in->type == vir::Type::F64,
                                       a64_vir_vector_register(res), RX16));
}

VPRIV void a64_vir_store_lower(A64VirContext *L, const vir::Insn *in)
{
    CodegenContext *e = L->context;
    int w = VIR_INSN_FLAG_WIDTH_LOG2(in->flags);
    uint32_t v = L->operand_values[1];
    bool xa = L->index_value && L->index_value == L->operand_values[0];
    CodegenLvalue l =
        xa ? VCC_LITERAL(CodegenLvalue, .kind = CodegenLvalueRegister,
                         .register_number = (uint8_t)L->index_base)
           : a64_vir_address_get(L, in->flags, RX16);
    int base_t = l.kind == CodegenLvalueSymbol ||
                 (l.kind == CodegenLvalueRegister &&
                  l.register_number == RX16); /* the address needs x16 */
    int rs = 0;

    if (L->operand_registers[1] != vir::VirRegisterNone &&
        a64_vir_register_is_float(L->operand_registers[1]) &&
        !(in->flags & vir::VirInsnFlagVol)) { /* straight from the v register */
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
        if (l.kind == CodegenLvalueRegister &&
            a64_vir_float_memory_access(
                L, false, w == 3,
                a64_vir_vector_register(L->operand_registers[1]),
                l.register_number, l.offset))
            return;
    }
    if (!xa && l.kind != CodegenLvalueSymbol &&
        L->operand_registers[1] != vir::VirRegisterNone &&
        a64_vir_register_is_float(
            L->operand_registers
                [1])) { /* ... a frame slot, a volatile one, a far offset: the record */
        e->volatile_untag_depth += (in->flags & vir::VirInsnFlagVol) != 0;
        a64_record_emit_memory(
            e, A64OpStf, w, 0, a64_vir_vector_register(L->operand_registers[1]),
            l.kind == CodegenLvalueFrame ? static_cast<int>(A64RegisterFrame)
                                         : l.register_number,
            l.offset);
        e->volatile_untag_depth -= (in->flags & vir::VirInsnFlagVol) != 0;
        return;
    }
    if (L->operand_registers[1] == vir::VirRegisterNone &&
        a64_vir_value_is_zero(L->function, v))
        rs = Zr;
    else if (L->operand_registers[1] != vir::VirRegisterNone &&
             a64_vir_register_is_float(L->operand_registers[1])) {
        if (base_t) {
            rs = RX17;
        } else {
            rs = RX16;
        }
        a64_record_emit_word(
            e,
            a64_word_fmov_from_vector(
                w == 3, rs, a64_vir_vector_register(L->operand_registers[1])));
    } else {
        int selected = 0;
        if (base_t) {
            selected = RX17;
        } else {
            selected = RX16;
        }
        rs = a64_vir_operand_general_register(L, 1, selected);
    }
    if (xa) {
        A64Record *x = a64_record_emit(e, A64OpStx);

        x->size = static_cast<uint8_t>(w), x->rd = static_cast<uint8_t>(rs),
        x->rn = static_cast<uint8_t>(L->index_base),
        x->rm = static_cast<uint8_t>(L->index_register);
        x->ra = L->index_extension, x->shift = L->index_shift;
        L->index_value = 0;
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
        e->volatile_untag_depth -= (in->flags & vir::VirInsnFlagVol) != 0;
    }
}

/* an address operand of memcpy/memset: base register and offset */
static int a64_vir_memory_block_address_get(A64VirContext *L, uint32_t k, int t,
                                            int64_t *off)
{
    uint32_t v = L->operand_values[k];

    *off = 0;
    if (L->operand_registers[k] == vir::VirRegisterNone &&
        a64_vir_value_is_constant(L->function, v) &&
        L->function->insns[v].op == vir::Op::Slotaddr) {
        *off = L->slot_offsets[L->function->insns[v].a] +
               a64_vir_constant_bits(&L->function->insns[v]);
        return A64RegisterFrame;
    }
    return a64_vir_operand_general_register(L, k, t);
}

VPRIV void a64_vir_memory_block_lower(A64VirContext *L, const vir::Insn *in)
{
    CodegenContext *e = L->context;
    auto n = static_cast<uint64_t>(
        a64_vir_constant_bits(&L->function->insns[in->c]));

    if (a64_vir_insn_is_big_memory(L->function, in)) {
        e->has_calls = true;
        a64_record_emit(e, A64OpBl)->reference = CODEGEN_FIXED_REFERENCE(
            in->op == vir::Op::Memcpy ? CodegenLibraryMemcpy
                                      : CodegenLibraryMemset);
        return;
    }
    if (in->op == vir::Op::Memset && !a64_vir_value_is_zero(L->function, in->b))
        a64_vir_fail(L, VIRBUILD_FAILURE(memset_nonzero_byte));
    {
        int64_t doff = 0, soff = 0;
        int d = a64_vir_memory_block_address_get(L, 0, RX17, &doff),
            s = in->op == vir::Op::Memcpy
                    ? a64_vir_memory_block_address_get(L, 1, RX16, &soff)
                    : Zr;

        if (d == RX17 || s == RX16)
            a64_vir_fail(L, VIRBUILD_FAILURE(memcpy_address_without_register));
        for (uint64_t o = 0; o < n;) {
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
                a64_record_emit_memory(e, A64OpSt, a64_size_log2(k), 0, Zr, d,
                                       doff + static_cast<int64_t>(o));
            }
            o += k;
        }
    }
}
} // namespace codegen

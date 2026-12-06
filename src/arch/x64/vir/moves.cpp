/* x86-64 lowering of VIR: register names and sizes, constants, the allocator's edits, edge copies, labels and jumps. */

#include <array>
#include "lowering-internal.h"
#include "common/fail.h"

VPRIV int x64_vir_register_number(uint8_t r)
{
    return r == vir::VIR_REGISTER_SCRATCH0   ? R11
           : r == vir::VIR_REGISTER_SCRATCH1 ? XMM15
           : VIR_REGISTER_CLASS(r) && VIR_REGISTER_NUMBER(r) >= 16
               ? X64_VECTOR_HIGH + VIR_REGISTER_NUMBER(r) - 16
           : VIR_REGISTER_CLASS(r) ? XMM0 + VIR_REGISTER_NUMBER(r)
                                   : VIR_REGISTER_NUMBER(r);
}

VPRIV int x64_vir_type_size(vir::Type t)
{
    if (vir::type_is_vector(t)) {
        return 16;
    } else if (t == vir::Type::I32 || t == vir::Type::F32) {
        return 4;
    } else {
        return 8;
    }
}

VPRIV int64_t x64_vir_constant_bits(const vir::Insn *i)
{
    return static_cast<int64_t>(static_cast<uint64_t>(i->c) << 32 | i->b);
}

VPRIV void x64_vir_text_append(x64_vir_context *L, const char *s)
{
    record *r = x64_record_emit(L->context, X64_OP_RAW);
    r->offset = static_cast<int32_t>(L->context->raw.n);
    r->reference = static_cast<uint32_t>(strlen(s));
    common::vtext_string_append(&L->context->raw, s);
}

/* ARM-compatible probe bits 0..7; bit 8 is a definition store, 10 an edge
 * exchange. Bit 9 only maps ordinary lowering (which may branch).
 * Mapping brackets emitted sites (including
 * layout duplicates), not just the allocator's static edit list. Raw records
 * deliberately stop folds: compare probes to a similarly mapped control. */
VPRIV void vx_mark(x64_vir_context *L, bool begin, unsigned bit, uint32_t b,
                   uint32_t pos, uint32_t v, uint32_t dst, uint32_t src,
                   uint32_t to)
{
    if (!L->map)
        return;
    std::array<char, 384> text;
    if (!begin) {
        x64_vir_text_append(L, "\t# vl-end\n");
        return;
    }
    uint32_t slot = v ? L->allocation->slot[v] : VIR_BLOCK_NONE;
    uint32_t param = 0;
    if (to != VIR_BLOCK_NONE)
        for (uint32_t j = 0; j < L->function->blocks[to].parameter_count; j++) {
            uint32_t q = L->function->blocks[to].first + j;
            uint32_t loc =
                L->allocation
                    ->operand_registers[L->allocation->block_offsets[to] + j];
            if (loc == vir::VIR_REGISTER_NONE &&
                L->allocation->slot[q] != VIR_BLOCK_NONE)
                loc = VIR_LOCATION_SLOT | L->allocation->slot[q];
            if (loc == dst) {
                param = q;
                break;
            }
        }
    const char *type_text = "void";
    if (v)
        type_text = vir::type_name(L->function->insns[v].type);
    snprintf(
        text.data(), sizeof text,
        "\t# vl-site id=%u bit=%u b=%u pos=%u v=%u dst=%u src=%u to=%u "
        "param=%u slot=%u off=%lld op=%s ty=%s bits=%llu\n",
        L->site++, bit, b, pos, v, dst, src, to, param, slot,
        static_cast<long long>(slot == VIR_BLOCK_NONE ? 0 : L->spill[slot]),
        v ? vir::opcode_info(L->function->insns[v].op).name : "none", type_text,
        static_cast<unsigned long long>(
            v && v < L->function->constant_count
                ? x64_vir_constant_bits(&L->function->insns[v])
                : 0));
    x64_vir_text_append(L, text.data());
}
VPRIV void vx_probe(x64_vir_context *L, unsigned bit)
{
    if (L->probe & (1u << bit))
        x64_vir_text_append(L, "\tnop\n");
}
VPRIV void x64_vir_simd_emit(x64_vir_context *L, const char *op, int d, int a,
                             int b)
{
    char s[160];
    /* A three-address noncommutative operation may overwrite its second source. */
    int out;
    if (d == b && d != a) {
        out = (XMM0 + 14);
    } else {
        out = d;
    }
    if (out != a)
        x64_record_emit_three_registers(L->context, X64_OP_MOV, 16, out, a,
                                        X64_REGISTER_NONE);
    snprintf(s, sizeof s, "\t%s\t%%xmm%d, %%xmm%d\n", op, b - XMM0, out - XMM0);
    x64_vir_text_append(L, s);
    if (out != d)
        x64_record_emit_three_registers(L->context, X64_OP_MOV, 16, d, out,
                                        X64_REGISTER_NONE);
}

/* VIR's x86 operation: two-address, so d takes a first; a unary one reads b
   = a from there */
VPRIV void x64_vir_x86_emit(x64_vir_context *L, uint32_t code, int d, int a,
                            int b)
{
    const char *mnemonic = x64_x86_code_mnemonic(code);
    char op[64];
    int source = b;

    if (code & X64_X86_SHIFT) {
        std::array<char, 96> text;
        if (d != a)
            x64_record_emit_three_registers(L->context, X64_OP_MOV, 16, d, a,
                                            X64_REGISTER_NONE);
        snprintf(text.data(), sizeof text, "\t%s\t$%u, %%xmm%d\n", mnemonic,
                 code >> 16 & 0xff, d - XMM0);
        x64_vir_text_append(L, text.data());
        return;
    }
    if (code & X64_X86_UNARY)
        source = a;
    if (code & X64_X86_IMMEDIATE)
        snprintf(op, sizeof op, "%s\t$%u,", mnemonic, code >> 16 & 0xff);
    else
        snprintf(op, sizeof op, "%s", mnemonic);
    x64_vir_simd_emit(L, op, d, a, source);
}

VPRIV void x64_vir_x86_wide_emit(x64_vir_context *L, uint32_t code, int d,
                                 int a, int b, vir::Type type,
                                 const char *memory)
{
    const char *mnemonic = x64_x86_code_mnemonic(code);
    std::array<char, 128> text;
    char r = 'y';

    if (type == vir::Type::I64x8) {
        r = 'z';
        /* EVEX names the bitwise ones by a lane width */
        if (!strcmp(mnemonic, "pand"))
            mnemonic = "pandq";
        else if (!strcmp(mnemonic, "por"))
            mnemonic = "porq";
        else if (!strcmp(mnemonic, "pxor"))
            mnemonic = "pxorq";
        else if (!strcmp(mnemonic, "cmpps") || !strcmp(mnemonic, "cmppd")) {
            /* a float compare into a mask register, its bits back to lanes */
            char lane = 'q';

            if (mnemonic[strlen(mnemonic) - 1] == 's')
                lane = 'd';
            snprintf(text.data(), sizeof text,
                     "\tv%s\t$%u, %%zmm%d, %%zmm%d, %%k1\n"
                     "\tvpmovm2%c\t%%k1, %%zmm%d\n",
                     mnemonic, code >> 16 & 0xff, x64_vector_index(b),
                     x64_vector_index(a), lane, x64_vector_index(d));
            x64_vir_text_append(L, text.data());
            return;
        } else if (!strncmp(mnemonic, "pcmp", 4)) {
            /* AVX-512 compares into a mask register: its bits back to lanes
             * (k1 holds nothing across instructions here) */
            snprintf(text.data(), sizeof text,
                     "\tv%s\t%%zmm%d, %%zmm%d, %%k1\n"
                     "\tvpmovm2%c\t%%k1, %%zmm%d\n",
                     mnemonic, x64_vector_index(b), x64_vector_index(a),
                     mnemonic[strlen(mnemonic) - 1], x64_vector_index(d));
            x64_vir_text_append(L, text.data());
            return;
        }
    }
    uint32_t immediate;

    if (!(code & (X64_X86_SHIFT | X64_X86_UNARY | X64_X86_IMMEDIATE)) &&
        x64_x86_shift_immediate_code(code, 0, &immediate))
        /* a shift by a count: the count in an xmm register */
        snprintf(text.data(), sizeof text,
                 "\tv%s\t%%xmm%d, %%%cmm%d, %%%cmm%d\n", mnemonic,
                 x64_vector_index(b), r, x64_vector_index(a), r,
                 x64_vector_index(d));
    else if (code & X64_X86_SHIFT)
        snprintf(text.data(), sizeof text, "\tv%s\t$%u, %%%cmm%d, %%%cmm%d\n",
                 mnemonic, code >> 16 & 0xff, r, x64_vector_index(a), r,
                 x64_vector_index(d));
    else if (code & X64_X86_UNARY) {
        if (code & X64_X86_IMMEDIATE)
            snprintf(text.data(), sizeof text,
                     "\tv%s\t$%u, %%%cmm%d, %%%cmm%d\n", mnemonic,
                     code >> 16 & 0xff, r, x64_vector_index(a), r,
                     x64_vector_index(d));
        else
            snprintf(text.data(), sizeof text, "\tv%s\t%%%cmm%d, %%%cmm%d\n",
                     mnemonic, r, x64_vector_index(a), r, x64_vector_index(d));
    } else if (code & X64_X86_IMMEDIATE) {
        snprintf(text.data(), sizeof text,
                 "\tv%s\t$%u, %%%cmm%d, %%%cmm%d, %%%cmm%d\n", mnemonic,
                 code >> 16 & 0xff, r, x64_vector_index(b), r,
                 x64_vector_index(a), r, x64_vector_index(d));
    } else if (memory) {
        snprintf(text.data(), sizeof text, "\tv%s\t%s, %%%cmm%d, %%%cmm%d\n",
                 mnemonic, memory, r, x64_vector_index(a), r,
                 x64_vector_index(d));
    } else {
        snprintf(text.data(), sizeof text,
                 "\tv%s\t%%%cmm%d, %%%cmm%d, %%%cmm%d\n", mnemonic, r,
                 x64_vector_index(b), r, x64_vector_index(a), r,
                 x64_vector_index(d));
    }
    x64_vir_text_append(L, text.data());
}

VPRIV void x64_vir_constant_materialize(x64_vir_context *L, uint8_t dst,
                                        uint32_t v)
{
    const vir::Insn *i = &L->function->insns[v];
    int d = x64_vir_register_number(dst);
    if (i->op == vir::Op::Fconst) {
        x64_record_emit_move_immediate(L->context, L->general_temporary,
                                       x64_vir_constant_bits(i));
        x64_record_emit_three_registers(
            L->context, X64_OP_MOV, x64_vir_type_size(i->type), d,
            L->general_temporary, X64_REGISTER_NONE);
    } else if (i->op == vir::Op::Iconst) {
        auto bits = static_cast<uint64_t>(x64_vir_constant_bits(i));
        /* A 32-bit destination zero-extends, and MOV preserves flags across edits. */
        int selected;
        if (bits <= UINT32_MAX) {
            selected = 4;
        } else {
            selected = 8;
        }
        x64_record_emit_three_registers(L->context, X64_OP_MOVI, selected, d,
                                        X64_REGISTER_NONE, X64_REGISTER_NONE)
            ->immediate = static_cast<int64_t>(bits);
    } else if (i->op == vir::Op::Symaddr &&
               CODEGEN_REFERENCE_KIND(i->a) >= CODEGEN_REFERENCE_TLS_LE) {
        record *r = x64_record_emit(L->context, X64_OP_TLS);
        r->registers[0] = static_cast<uint8_t>(d);
        if (CODEGEN_REFERENCE_KIND(i->a) == CODEGEN_REFERENCE_TLS_BASE)
            r->condition = 3;
        if (CODEGEN_REFERENCE_KIND(i->a) == CODEGEN_REFERENCE_TLS_OFFSET)
            r->condition = 4;
        r->reference = CODEGEN_REFERENCE_MAKE(CODEGEN_REFERENCE_SYMBOL,
                                              CODEGEN_REFERENCE_INDEX(i->a));
        /* Rematerialization may run between a compare and its branch. */
        if (x64_vir_constant_bits(i)) {
            codegen_lvalue offset = {.kind = CODEGEN_LVALUE_REGISTER,
                                     .register_number = static_cast<uint8_t>(d),
                                     .offset = x64_vir_constant_bits(i)};
            x64_record_emit_memory(L->context, X64_OP_LEA, 8, d, &offset,
                                   false);
        }
    } else if (i->op == vir::Op::Symaddr &&
               codegen_symbol_needs_got(L->context->compile_context, i->a)) {
        record *r = x64_record_emit_three_registers(
            L->context, X64_OP_GOT, 8, d, X64_REGISTER_NONE, X64_REGISTER_NONE);
        r->reference = i->a;
        if (x64_vir_constant_bits(i))
            x64_record_emit_three_registers(L->context, X64_OP_ADDI, 8, d, d,
                                            X64_REGISTER_NONE)
                ->immediate = x64_vir_constant_bits(i);
    } else {
        codegen_lvalue a = {
            .kind = static_cast<uint8_t>(i->op == vir::Op::Slotaddr
                                             ? CODEGEN_LVALUE_FRAME
                                             : CODEGEN_LVALUE_SYMBOL),
            .reference = i->a,
            .offset = x64_vir_constant_bits(i) +
                      (i->op == vir::Op::Slotaddr ? L->slot[i->a] : 0)};
        /* A local is below the frame base: the address past the end of the
		 * topmost one has offset 0 there, which a Windows frame with saved
		 * registers would not shift past them.  Take the local's address,
		 * then add. */
        int64_t past = 0;

        if (i->op == vir::Op::Slotaddr && L->slot[i->a] < 0 && a.offset >= 0) {
            past = x64_vir_constant_bits(i);
            a.offset -= past;
        }
        /* (an addend past a 32-bit displacement: the symbol's address, then
           the addend added from a register) */
        int64_t far = 0;
        if (i->op == vir::Op::Symaddr &&
            (a.offset < INT32_MIN / 2 || a.offset > INT32_MAX / 2)) {
            far = a.offset;
            a.offset = 0;
        }
        x64_record_emit_memory(L->context, X64_OP_LEA, 8, d, &a, false);
        if (far) {
            x64_record_emit_three_registers(
                L->context, X64_OP_MOVI, 8, L->general_temporary,
                X64_REGISTER_NONE, X64_REGISTER_NONE)
                ->immediate = far;
            x64_record_emit_three_registers(L->context, X64_OP_ADD, 8, d, d,
                                            L->general_temporary);
        }
        if (past) {
            codegen_lvalue more = {.kind = CODEGEN_LVALUE_REGISTER,
                                   .register_number = static_cast<uint8_t>(d),
                                   .offset = past};
            x64_record_emit_memory(L->context, X64_OP_LEA, 8, d, &more, false);
        }
    }
}

VPRIV void x64_vir_slot_access(x64_vir_context *L, bool load, uint8_t reg,
                               uint32_t s)
{
    codegen_lvalue a = {.kind = CODEGEN_LVALUE_FRAME, .offset = L->spill[s]};
    x64_record_emit_memory(L->context, load ? X64_OP_LD : X64_OP_ST,
                           L->allocation->slot_sizes[s],
                           x64_vir_register_number(reg), &a, false);
}

/* a register copy at the width of value v: x64_mov copies 16 bytes of an xmm
   register, and a wide value has 32 or 64 */
static void x64_vir_value_move(x64_vir_context *L, int d, int s, uint32_t v)
{
    int size = static_cast<int>(vir::type_size(L->function->insns[v].type));

    if (d == s)
        return;
    if (size > 16)
        x64_record_emit_three_registers(L->context, X64_OP_MOV, size, d, s,
                                        X64_REGISTER_NONE);
    else
        x64_mov(L->context, d, s);
}

/* d and s trade places through tmp.  value is one of the two: the other may
   be a wider vector, so vector registers move at the function's widest */
static void x64_vir_exchange(x64_vir_context *L, uint8_t tmp, uint8_t d,
                             uint8_t s, uint32_t value)
{
    int t = x64_vir_register_number(tmp), x = x64_vir_register_number(d),
        y = x64_vir_register_number(s);

    if (VIR_REGISTER_CLASS(d) && L->vector_size > 16) {
        x64_record_emit_three_registers(L->context, X64_OP_MOV, L->vector_size,
                                        t, x, X64_REGISTER_NONE);
        x64_record_emit_three_registers(L->context, X64_OP_MOV, L->vector_size,
                                        x, y, X64_REGISTER_NONE);
        x64_record_emit_three_registers(L->context, X64_OP_MOV, L->vector_size,
                                        y, t, X64_REGISTER_NONE);
        return;
    }
    x64_vir_value_move(L, t, x, value);
    x64_vir_value_move(L, x, y, value);
    x64_vir_value_move(L, y, t, value);
}

VPRIV void vx_edit(x64_vir_context *L, const vir::Edit *x)
{
    unsigned bit;
    if (x->kind == vir::VIR_EDIT_RELOAD) {
        bit = 0;
    } else if (x->kind == vir::VIR_EDIT_REMATERIALIZE) {
        bit = 1;
    } else if (x->kind == vir::VIR_EDIT_MOVE) {
        bit = 2;
    } else {
        bit = 3;
    }
    vx_mark(L, true, bit, L->map_block, x->pos, x->value, x->dst, x->src,
            VIR_BLOCK_NONE);
    switch (x->kind) {
    case vir::VIR_EDIT_REMATERIALIZE:
        x64_vir_constant_materialize(L, x->dst, x->value);
        break;
    case vir::VIR_EDIT_RELOAD:
        x64_vir_slot_access(L, true, x->dst, L->allocation->slot[x->value]);
        break;
    case vir::VIR_EDIT_STORE:
        x64_vir_slot_access(L, false, x->src, L->allocation->slot[x->value]);
        break;
    case vir::VIR_EDIT_MOVE:
        x64_vir_value_move(L, x64_vir_register_number(x->dst),
                           x64_vir_register_number(x->src), x->value);
        break;
    default:
        VBUG("swapped or tied operand in x64_vir_fixed_registers_get");
    }
    vx_probe(L, bit);
    vx_mark(L, false, bit, 0, 0, 0, 0, 0, 0);
}

VPRIV void x64_vir_edge_emit(x64_vir_context *L, uint32_t b, uint32_t k)
{
    uint32_t g =
        L->allocation->edge_indices[L->allocation->slot_offsets[b] + k];
    if (g == VIR_BLOCK_NONE)
        return;
    vx_edge_moves(L, g);
}

/* edge g's moves */
VPRIV void vx_edge_moves(x64_vir_context *L, uint32_t g)
{
    const vir::AllocEdge *ed = &L->allocation->edge[g];
    for (uint32_t j = 0; j < ed->count; j++) {
        const vir::EdgeMove *m = &L->allocation->move[ed->first + j];
        bool ds = m->dst & VIR_LOCATION_SLOT, ss = m->src & VIR_LOCATION_SLOT;
        uint32_t d = m->dst & ~VIR_LOCATION_SLOT,
                 s = m->src & ~VIR_LOCATION_SLOT;
        auto tmp = static_cast<uint8_t>(
            vir::register_class(L->function->insns[m->value].type)
                ? VIR_REGISTER_MAKE(1, 14)
                : L->general_temporary);
        unsigned bit;
        if (m->kind == vir::VIR_EDIT_REMATERIALIZE) {
            bit = 4;
        } else if (m->kind == vir::VIR_EDIT_EXCHANGE) {
            bit = 10;
        } else if (ds) {
            bit = 5;
        } else if (ss) {
            bit = 6;
        } else {
            bit = 7;
        }
        vx_mark(L, true, bit, ed->from, ed->first + j, m->value, m->dst, m->src,
                ed->to);
        if (m->kind == vir::VIR_EDIT_REMATERIALIZE) {
            uint8_t selected;
            if (ds) {
                selected = tmp;
            } else {
                selected = static_cast<uint8_t>(d);
            }
            x64_vir_constant_materialize(L, selected, m->value);
            if (ds)
                x64_vir_slot_access(L, false, tmp, d);
        } else if (m->kind == vir::VIR_EDIT_EXCHANGE) {
            /* Exchanges are register-only; use the second reserved scratch. */
            x64_vir_exchange(L, tmp, static_cast<uint8_t>(d),
                             static_cast<uint8_t>(s), m->value);
        } else if (ds && ss) {
            x64_vir_slot_access(L, true, tmp, s);
            x64_vir_slot_access(L, false, tmp, d);
        } else if (ds)
            x64_vir_slot_access(L, false, static_cast<uint8_t>(s), d);
        else if (ss)
            x64_vir_slot_access(L, true, static_cast<uint8_t>(d), s);
        else
            x64_vir_value_move(
                L, x64_vir_register_number(static_cast<uint8_t>(d)),
                x64_vir_register_number(static_cast<uint8_t>(s)), m->value);
        vx_probe(L, bit);
        vx_mark(L, false, bit, 0, 0, 0, 0, 0, 0);
    }
}

/* Put edge copies out of line. Branches without copies name their real block. */
VPRIV uint32_t x64_vir_edge_target(x64_vir_context *L, uint32_t b, uint32_t k,
                                   uint32_t target)
{
    uint32_t g =
        L->allocation->edge_indices[L->allocation->slot_offsets[b] + k];
    if (g == VIR_BLOCK_NONE || !L->allocation->edge[g].count)
        return L->label[L->chase[target]];
    if (!L->edge_labels[g])
        L->edge_labels[g] = virbuild_walk_label_new(L->context);
    return L->edge_labels[g];
}

VPRIV uint32_t x64_vir_block_next(const x64_vir_context *L)
{
    if (!L->may_fall_through)
        return VIR_BLOCK_NONE;
    uint32_t p = L->position[L->block_current], nb = L->function->block_count;

    while (++p < nb && L->order[p] && L->chase[L->order[p]] != L->order[p])
        ;
    return p < nb ? L->order[p] : VIR_BLOCK_NONE;
}

VPRIV void x64_vir_goto_emit(x64_vir_context *L, uint32_t b, uint32_t target)
{
    uint32_t t = L->chase[target], next = x64_vir_block_next(L);

    if (vir::layout_duplicate(L->function, L->loops, L->rotations, b, t, next,
                              L->dup, !L->context->unit->cleanups_disabled)) {
        L->dup++;
        virbuild_lower_block(&L->drv, t);
        L->dup--;
        return;
    }
    if (t != next)
        x64_jump(L->context, L->label[t]);
}

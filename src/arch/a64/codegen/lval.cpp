/* vcc code generator: lvalues from expressions, typed loads and stores */
#include "../../../codegen/codegen-internal.h"

/* ---------------- lvalues from expressions ---------------- */

static int bf_bytes(int bits)
{
    if (bits <= 8) {
        return 1;
    } else if (bits <= 16) {
        return 2;
    } else if (bits <= 32) {
        return 4;
    } else {
        return 8;
    }
}

/*
 * _Atomic objects (AST_TYPE_FLAG_ATOMIC) in memory: every access is sequentially
 * consistent through LSE, as clang does for armv8.1-a: ldar, stlr, and
 * casal loops for read-modify-write (expr.c atomic_rmw).
 */
VPRIV bool is_atomic_lv(codegen_context *e, const codegen_lvalue *l,
                        cc::ast_qualified_type t)
{
    return unlikely(T(e->compile_context, t)->flags &
                    cc::AST_TYPE_FLAG_ATOMIC) &&
           l->kind != CODEGEN_LVALUE_GLOBAL_REGISTER && !l->is_bitfield;
}

/* log2 of an atomic access's size; fatal for what has no single instruction */
VPRIV int atomic_sz(codegen_context *e, cc::ast_qualified_type t)
{
    cc::Context *c = e->compile_context;
    uint64_t n = codegen_type_size(c, t);

    if (n != 1 && n != 2 && n != 4 && n != 8)
        codegen_fatal_report(e, 0, "%u-byte _Atomic objects are not supported",
                             static_cast<unsigned>(n));
    return a64_size_log2(n);
}

/* the exact address of l in a register; *own: the caller frees it */
VPRIV int atomic_addr(codegen_context *e, codegen_lvalue *l, bool *own)
{
    codegen_value a;

    if (l->kind == CODEGEN_LVALUE_REGISTER) {
        if (l->offset)
            a64_record_emit_immediate(e, A64_OP_ADDI, 1, l->register_number,
                                      l->register_number, l->offset);
        l->offset = 0;
        *own = false;
        return l->register_number;
    }
    a = laddr(e, l);
    *own = true;
    return toreg(e, &a);
}

static codegen_value ldar_load(codegen_context *e, codegen_lvalue *l,
                               cc::ast_qualified_type t)
{
    cc::Context *c = e->compile_context;
    int sz = atomic_sz(e, t), r, ra;
    bool own;

    if (codegen_type_is_float(c, t))
        fpk(e, t);
    ra = atomic_addr(e, l, &own);
    r = treg(e);
    a64_record_emit_word(e, static_cast<unsigned>(sz) << 30 | 0x08dffc00u |
                                static_cast<unsigned>(ra) << 5 |
                                static_cast<unsigned>(r)); /* ldar */
    if (own)
        tfree(e, ra);
    if (codegen_type_is_aggregate(c, t)) {
        /* Aggregate values are addresses. Materialize one atomic snapshot,
		 * rather than returning the address of mutable atomic storage. */
        codegen_lvalue tmp = {
            .kind = CODEGEN_LVALUE_FRAME,
            .align = 1u << sz,
            .offset = a64_frame_slot_allocate(e, 1u << sz, 1u << sz)};
        a64_lvalue_store(e, r, &tmp, 0, static_cast<int>(1u << sz));
        tfree(e, r);
        return laddr(e, &tmp);
    }
    if (sz < 3 && !codegen_type_is_float(c, t) && codegen_type_is_signed(c, t))
        extend(e, r, r, 1 << sz, true);
    return codegen_value_register(r);
}

static void stlr_store(codegen_context *e, codegen_lvalue *l,
                       cc::ast_qualified_type t, codegen_value *v)
{
    cc::Context *c = e->compile_context;
    int sz = atomic_sz(e, t), r, ra;
    bool own;
    bool aggregate = codegen_type_is_aggregate(c, t);

    if (aggregate) {
        cc::ast_qualified_type plain = AST_QUALIFIED_TYPE(T(c, t)->n, 0);
        uint64_t bytes = codegen_type_size(c, plain);
        codegen_lvalue src = {.kind = CODEGEN_LVALUE_REGISTER,
                              .register_number =
                                  static_cast<uint8_t>(toreg(e, v)),
                              .align = codegen_type_alignment(c, plain)};
        if (bytes != (1u << sz)) {
            /* Atomic layout may round a three-byte record up to four bytes.
			 * Do not read the rounded padding past the source object. */
            codegen_lvalue tmp = {
                .kind = CODEGEN_LVALUE_FRAME,
                .align = 1u << sz,
                .offset = a64_frame_slot_allocate(e, 1u << sz, 1u << sz)};
            a64_lvalue_store(e, ZR, &tmp, 0, static_cast<int>(1u << sz));
            codegen_value addr = laddr(e, &tmp);
            copy_mem(e, toreg(e, &addr), src.register_number, bytes);
            val_free(e, &addr);
            src = tmp;
        }
        r = treg(e);
        a64_lvalue_load(e, r, &src, static_cast<int>(1u << sz), 0);
    } else {
        if (v->kind == CODEGEN_VALUE_CONSTANT && v->integer == 0) {
            r = ZR;
        } else {
            r = toreg(e, v);
        }
    }
    ra = atomic_addr(e, l, &own);
    a64_record_emit_word(e, static_cast<unsigned>(sz) << 30 | 0x089ffc00u |
                                static_cast<unsigned>(ra) << 5 |
                                static_cast<unsigned>(r)); /* stlr */
    if (own)
        tfree(e, ra);
    if (aggregate)
        tfree(e, r);
}

/* Read/write one word of a wide bit-field. Use only bytes covered by the
   field, including packed fields whose final byte is at the object's end. */
static int bf_piece(int pos, int width)
{
    int bytes = (pos + width + 7) / 8;
    if (bytes >= 8) {
        return 8;
    } else if (bytes >= 4) {
        return 4;
    } else if (bytes >= 2) {
        return 2;
    } else {
        return 1;
    }
}

static int bf_read_word(codegen_context *e, const codegen_lvalue *l, int start,
                        int width)
{
    codegen_lvalue u = *l;
    int pos = (l->bit_offset + start) % 8, done = 0;
    int out = treg(e), part = treg(e);
    u.offset += (l->bit_offset + start) / 8;
    a64_record_emit_move_immediate(e, 1, out, 0);
    while (width) {
        int size = bf_piece(pos, width), bits = size * 8 - pos;
        if (bits > width)
            bits = width;
        a64_lvalue_load(e, part, &u, size, 0);
        if (pos)
            a64_record_emit_bitfield(e, A64_OP_UBFM, 1, part, part, pos, 63);
        a64_record_emit_bitfield(e, A64_OP_BFM, 1, out, part, (64 - done) & 63,
                                 bits - 1);
        done += bits, width -= bits, pos = 0, u.offset += size;
    }
    tfree(e, part);
    return out;
}

static void bf_write_word(codegen_context *e, const codegen_lvalue *l,
                          int start, int width, int value)
{
    codegen_lvalue u = *l;
    int pos = (l->bit_offset + start) % 8, done = 0;
    int old = treg(e), part = treg(e);
    u.offset += (l->bit_offset + start) / 8;
    while (width) {
        int size = bf_piece(pos, width), bits = size * 8 - pos;
        if (bits > width)
            bits = width;
        if (done)
            shift_imm(e, A64_OP_LSRV, 1, part, value, done);
        else
            a64_record_emit_move(e, 1, part, value);
        if (bits == size * 8) {
            a64_lvalue_store(e, part, &u, 0, size);
        } else {
            a64_lvalue_load(e, old, &u, size, 0);
            a64_record_emit_bitfield(e, A64_OP_BFM, 1, old, part,
                                     (64 - pos) & 63, bits - 1);
            a64_lvalue_store(e, old, &u, 0, size);
        }
        done += bits, width -= bits, pos = 0, u.offset += size;
    }
    tfree(e, part);
    tfree(e, old);
}

static void bf_extend_wide(codegen_context *e, const codegen_lvalue *l,
                           codegen_value *v)
{
    if (l->width > 64) {
        int selected;
        if (l->is_signed) {
            selected = A64_OP_SBFM;
        } else {
            selected = A64_OP_UBFM;
        }
        a64_record_emit_bitfield(e, selected, 1, v->register_high,
                                 v->register_high, 0, l->width - 65);
    } else {
        int selected_2;
        if (l->is_signed) {
            selected_2 = A64_OP_SBFM;
        } else {
            selected_2 = A64_OP_UBFM;
        }
        a64_record_emit_bitfield(e, selected_2, 1, v->register_number,
                                 v->register_number, 0, l->width - 1);
        if (l->is_signed)
            a64_record_emit_bitfield(e, A64_OP_SBFM, 1, v->register_high,
                                     v->register_number, 63, 63);
        else
            a64_record_emit_move_immediate(e, 1, v->register_high, 0);
    }
}

static codegen_value bf_load_wide(codegen_context *e, const codegen_lvalue *l)
{
    int low;
    if (l->width < 64) {
        low = static_cast<int>(l->width);
    } else {
        low = 64;
    }
    codegen_value v = {.kind = CODEGEN_VALUE_REGISTER_PAIR,
                       .register_number =
                           static_cast<uint8_t>(bf_read_word(e, l, 0, low))};
    v.register_high = static_cast<uint8_t>(
        l->width > 64 ? bf_read_word(e, l, 64, l->width - 64) : treg(e));
    bf_extend_wide(e, l, &v);
    return v;
}

/* Materialize a wide scalar field without reading outside its covered bytes.
 * Extend from the field precision, rather than the declared storage width. */
static codegen_value bf_load_big(codegen_context *e, const codegen_lvalue *l,
                                 cc::ast_qualified_type t)
{
    uint64_t size = codegen_type_size(e->compile_context, t);
    codegen_lvalue dst = {
        .kind = CODEGEN_LVALUE_FRAME,
        .align = 8,
        .offset = a64_frame_slot_allocate(
            e, size, codegen_type_alignment(e->compile_context, t))};
    int fill = treg(e);
    a64_record_emit_move_immediate(e, 1, fill, 0);
    for (uint64_t off = 0; off < size; off += 8) {
        int bits = static_cast<int>(l->width) - static_cast<int>(off * 8);
        if (bits > 0) {
            if (bits > 64)
                bits = 64;
            int r = bf_read_word(e, l, static_cast<int>(off * 8), bits);
            if (off * 8 + static_cast<uint64_t>(bits) == l->width) {
                if (l->is_signed) {
                    a64_record_emit_bitfield(e, A64_OP_SBFM, 1, r, r, 0,
                                             bits - 1);
                    shift_imm(e, A64_OP_ASRV, 1, fill, r, 63);
                }
            }
            a64_lvalue_store(e, r, &dst, static_cast<int64_t>(off), 8);
            tfree(e, r);
        } else
            a64_lvalue_store(e, fill, &dst, static_cast<int64_t>(off), 8);
    }
    tfree(e, fill);
    return laddr(e, &dst);
}

static codegen_value load1(codegen_context *e, codegen_lvalue *l,
                           cc::ast_qualified_type t);

/* a volatile access stays untagged: opt.c then leaves its slot alone */
VPRIV codegen_value load(codegen_context *e, codegen_lvalue *l,
                         cc::ast_qualified_type t)
{
    codegen_value v;
    int vol =
        (AST_QUALIFIED_TYPE_QUALIFIERS(t) & cc::AST_QUALIFIER_VOLATILE) != 0;

    e->volatile_untag_depth += vol;
    v = load1(e, l, t);
    e->volatile_untag_depth -= vol;
    return v;
}

static codegen_value load1(codegen_context *e, codegen_lvalue *l,
                           cc::ast_qualified_type t)
{
    cc::Context *c = e->compile_context;
    uint64_t size = codegen_type_size(c, t);
    int r;

    if (is_atomic_lv(e, l, t))
        return ldar_load(e, l, t);
    if (l->is_bitfield && codegen_type_is_bitint_big(c, t))
        return bf_load_big(e, l, t);
    if (codegen_type_is_aggregate(c, t) || codegen_type_is_function(c, t))
        return laddr(e, l);
    if (codegen_type_is_float(c, t) && !codegen_type_is_long_double(c, t))
        fpk(e, t); /* bits, zero-extended (below: not signed) */
    if (l->kind == CODEGEN_LVALUE_GLOBAL_REGISTER ||
        l->kind == CODEGEN_LVALUE_LOCAL_REGISTER) {
        r = treg(e);
        a64_record_emit_move(e, 1, r, l->register_number);
        return codegen_value_register(r);
    }
    if (l->dynamic_bit_slot) {
        codegen_lvalue bs = {.kind = CODEGEN_LVALUE_FRAME,
                             .align = 8,
                             .offset = l->dynamic_bit_slot};
        r = treg(e);
        a64_lvalue_load(e, r, l, 1, 0);
        codegen_value v = arith(
            e, lex::LEX_TOKEN_GREATER_GREATER,
            codegen_type_primitive(cc::AST_TYPE_UNSIGNED_LONG),
            codegen_value_register(r),
            load(e, &bs, codegen_type_primitive(cc::AST_TYPE_UNSIGNED_LONG)));
        return arith(e, lex::LEX_TOKEN_AMPERSAND,
                     codegen_type_primitive(cc::AST_TYPE_UNSIGNED_LONG), v,
                     codegen_value_constant(1));
    }

    if (l->is_bitfield && size == 16)
        return bf_load_wide(e, l);
    if (l->is_bitfield) {
        int bits = l->bit_offset + l->width, nb = bf_bytes(bits);

        if (bits > 64) {
            /* straddles 8 bytes (packed): the low 64 - bitoff bits, then the rest from byte 8 on */
            codegen_lvalue l2 = *l;
            int h = treg(e);

            if (bits - 64 > 64)
                codegen_fatal_report(e, 0, "unsupported bit-field layout");
            r = treg(e);
            a64_lvalue_load(e, r, l, 8, 0);
            l2.offset += 8;
            a64_lvalue_load(e, h, &l2, bf_bytes(bits - 64), 0);
            a64_record_emit_bitfield(e, A64_OP_UBFM, 1, r, r, l->bit_offset,
                                     63);
            a64_record_emit_bitfield(
                e, A64_OP_BFM, 1, r, h, l->bit_offset,
                bits - 64 - 1); /* bfi r, h, #(64 - bitoff), #(bits - 64) */
            tfree(e, h);
            int selected;
            if (l->is_signed) {
                selected = A64_OP_SBFM;
            } else {
                selected = A64_OP_UBFM;
            }
            a64_record_emit_bitfield(e, selected, 1, r, r, 0, l->width - 1);
            return codegen_value_register(r);
        }
        r = treg(e);
        a64_lvalue_load(e, r, l, nb, 0);
        int selected_2;
        if (l->is_signed) {
            selected_2 = A64_OP_SBFM;
        } else {
            selected_2 = A64_OP_UBFM;
        }
        a64_record_emit_bitfield(e, selected_2, 1, r, r, l->bit_offset,
                                 l->bit_offset + l->width - 1);
        return codegen_value_register(r);
    }
    if (size == 16) {
        codegen_value v = {.kind = CODEGEN_VALUE_REGISTER_PAIR};
        codegen_lvalue h = *l;

        v.register_number = static_cast<uint8_t>(treg(e));
        v.register_high = static_cast<uint8_t>(treg(e));
        a64_lvalue_load(e, v.register_number, l, 8, 0);
        h.offset += 8;
        a64_lvalue_load(e, v.register_high, &h, 8, 0);
        return v;
    }
    r = treg(e);
    if (size == 0)
        a64_record_emit_move_immediate(e, 1, r, 0);
    else
        a64_lvalue_load(e, r, l, static_cast<int>(size),
                        size < 8 && !codegen_type_is_float(c, t) &&
                                codegen_type_is_signed(c, t)
                            ? 1
                            : 0);
    return codegen_value_register(r);
}

/* store v (of type t) to l; v is consumed unless keep; returns v (in a register if kept) */
static void store1(codegen_context *e, codegen_lvalue *l,
                   cc::ast_qualified_type t, codegen_value *v);

VPRIV void store(codegen_context *e, codegen_lvalue *l,
                 cc::ast_qualified_type t, codegen_value *v)
{
    int vol =
        (AST_QUALIFIED_TYPE_QUALIFIERS(t) & cc::AST_QUALIFIER_VOLATILE) != 0;

    e->volatile_untag_depth += vol;
    store1(e, l, t, v);
    e->volatile_untag_depth -= vol;
}

static void store1(codegen_context *e, codegen_lvalue *l,
                   cc::ast_qualified_type t, codegen_value *v)
{
    cc::Context *c = e->compile_context;
    uint64_t size = codegen_type_size(c, t);

    if (is_atomic_lv(e, l, t)) {
        stlr_store(e, l, t, v);
        return;
    }
    if (l->is_bitfield && codegen_type_is_bitint_big(c, t)) {
        codegen_lvalue src = {.kind = CODEGEN_LVALUE_REGISTER,
                              .register_number =
                                  static_cast<uint8_t>(toreg(e, v)),
                              .align = 8};
        int r = treg(e);
        for (unsigned bit = 0; bit < l->width; bit += 64) {
            unsigned bits = l->width - bit;
            if (bits > 64)
                bits = 64;
            src.offset = bit / 8;
            a64_lvalue_load(e, r, &src, 8, 0);
            bf_write_word(e, l, static_cast<int>(bit), static_cast<int>(bits),
                          r);
        }
        tfree(e, r);
        /* Assignment yields the converted field value without rereading a
		 * potentially volatile destination. */
        src.offset = 0;
        src.width = l->width;
        src.is_signed = l->is_signed;
        codegen_value result = bf_load_big(e, &src, t);
        val_free(e, v);
        *v = result;
        return;
    }
    if (codegen_type_is_aggregate(c, t)) {
        codegen_value d = laddr(e, l);
        int rs = toreg(e, v), rd = toreg(e, &d);

        if (codegen_type_is_sve(c, t)) {
            /* the bytes of this vector length, through z31 or p15: ldr, str */
            uint32_t z;
            if (codegen_type_is_sve_predicate(c, t)) {
                z = 15;
            } else {
                z = static_cast<uint32_t>(0x4000 | 31);
            }

            a64_record_emit_word(e, 0x85800000u | z |
                                        static_cast<unsigned>(rs) << 5);
            a64_record_emit_word(e, 0xe5800000u | z |
                                        static_cast<unsigned>(rd) << 5);
        } else {
            copy_mem(e, rd, rs, size);
        }
        val_free(e, &d);
        return;
    }
    if (l->kind == CODEGEN_LVALUE_GLOBAL_REGISTER) {
        int r = toreg(e, v);

        a64_record_emit_move(e, 1, l->register_number, r);
        return;
    }
    if (l->kind == CODEGEN_LVALUE_LOCAL_REGISTER) {
        /* the register holds what a load from a slot would give */
        if (v->kind == CODEGEN_VALUE_CONSTANT) {
            a64_record_emit_move_immediate(
                e, 1, l->register_number,
                static_cast<int64_t>(
                    codegen_integer_truncate(c, v->integer, t)));
        } else {
            int r = toreg(e, v);

            if (size < 8)
                extend(e, l->register_number, r, static_cast<int>(size),
                       codegen_type_is_signed(c, t));
            else
                a64_record_emit_move(e, 1, l->register_number, r);
        }
        return;
    }
    if (l->dynamic_bit_slot) {
        codegen_lvalue bs = {.kind = CODEGEN_LVALUE_FRAME,
                             .align = 8,
                             .offset = l->dynamic_bit_slot};
        codegen_value mask = arith(
            e, lex::LEX_TOKEN_LESS_LESS,
            codegen_type_primitive(cc::AST_TYPE_UNSIGNED_LONG),
            codegen_value_constant(1),
            load(e, &bs, codegen_type_primitive(cc::AST_TYPE_UNSIGNED_LONG)));
        int rm = treg(e), rv = toreg(e, v), ro = treg(e), rn = treg(e);
        a64_record_emit_move(e, 1, rm, mask.register_number);
        a64_lvalue_load(e, ro, l, 1, 0);
        codegen_value old =
            arith(e, lex::LEX_TOKEN_AMPERSAND,
                  codegen_type_primitive(cc::AST_TYPE_UNSIGNED_LONG),
                  codegen_value_register(ro),
                  arith(e, lex::LEX_TOKEN_CARET,
                        codegen_type_primitive(cc::AST_TYPE_UNSIGNED_LONG),
                        mask, codegen_value_constant(-1)));
        a64_record_emit_move(e, 1, rn, rv);
        codegen_value nv =
            arith(e, lex::LEX_TOKEN_MINUS,
                  codegen_type_primitive(cc::AST_TYPE_UNSIGNED_LONG),
                  codegen_value_constant(0), codegen_value_register(rn));
        nv = arith(e, lex::LEX_TOKEN_AMPERSAND,
                   codegen_type_primitive(cc::AST_TYPE_UNSIGNED_LONG), nv,
                   codegen_value_register(rm));
        old =
            arith(e, lex::LEX_TOKEN_PIPE,
                  codegen_type_primitive(cc::AST_TYPE_UNSIGNED_LONG), old, nv);
        codegen_lvalue byte = *l;
        byte.is_bitfield = 0, byte.dynamic_bit_slot = 0;
        store(e, &byte, codegen_type_primitive(cc::AST_TYPE_UNSIGNED_CHAR),
              &old);
        val_free(e, &old);
        return;
    }

    if (l->is_bitfield && size == 16) {
        toreg2(e, v, l->is_signed);
        int width_2;
        if (l->width < 64) {
            width_2 = static_cast<int>(l->width);
        } else {
            width_2 = 64;
        }
        bf_write_word(e, l, 0, width_2, v->register_number);
        if (l->width > 64)
            bf_write_word(e, l, 64, l->width - 64, v->register_high);
        bf_extend_wide(e, l, v);
        return;
    }
    if (l->is_bitfield && l->bit_offset + l->width > 64) {
        /* straddles 8 bytes: see load() */
        int bits = l->bit_offset + l->width, nb = bf_bytes(bits - 64);
        int r = toreg(e, v), w = treg(e), lo = 64 - l->bit_offset;
        codegen_lvalue l2 = *l;

        a64_lvalue_load(e, w, l, 8, 0);
        a64_record_emit_bitfield(e, A64_OP_BFM, 1, w, r,
                                 (64 - l->bit_offset) & 63, lo - 1);
        a64_lvalue_store(e, w, l, 0, 8);
        l2.offset += 8;
        a64_lvalue_load(e, w, &l2, nb, 0);
        shift_imm(e, A64_OP_LSRV, 1, R_X16, r, lo);
        a64_record_emit_bitfield(e, A64_OP_BFM, 1, w, R_X16, 0, bits - 64 - 1);
        a64_lvalue_store(e, w, l, 8, nb);
        tfree(e, w);
        return;
    }
    if (l->is_bitfield) {
        int bits = l->bit_offset + l->width, nb = bf_bytes(bits);
        int r = toreg(e, v), w = treg(e);
        codegen_lvalue l2 = *l;

        a64_lvalue_load(e, w, &l2, nb, 0);
        /* bfi w, r, #bitoff, #width = bfm w, r, #(-bitoff mod 64), #(width-1) */
        a64_record_emit_bitfield(e, A64_OP_BFM, 1, w, r,
                                 (64 - l->bit_offset) & 63, l->width - 1);
        a64_lvalue_store(e, w, l, 0, nb);
        tfree(e, w);
        return;
    }
    if (size == 16) {
        toreg2(e, v, true);
        a64_lvalue_store(e, v->register_number, l, 0, 8);
        a64_lvalue_store(e, v->register_high, l, 8, 8);
        return;
    }
    if (size == 0)
        return;
    if (v->kind == CODEGEN_VALUE_CONSTANT && v->integer == 0) {
        a64_lvalue_store(e, ZR, l, 0, static_cast<int>(size));
        return;
    }
    {
        int r = toreg(e, v);

        a64_lvalue_store(e, r, l, 0, static_cast<int>(size));
    }
}

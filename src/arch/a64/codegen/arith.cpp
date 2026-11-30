/* vcc code generator: integer helpers, truth tests, casts, arithmetic */
#include "common/literal.h"
#include "../../../codegen/codegen-internal.h"

/* ---------------- integer helpers ---------------- */

/* extend the low `from` bytes of r to 64 bits */
VPRIV void extend(codegen_context *e, int rd, int rs, int from, bool sgn)
{
    switch (from) {
    case 1: {
        int selected;
        if (sgn) {
            selected = A64_OP_SBFM;
        } else {
            selected = A64_OP_UBFM;
        }
        a64_record_emit_bitfield(e, selected, 1, rd, rs, 0, 7);
    } break;
    case 2: {
        int selected_2;
        if (sgn) {
            selected_2 = A64_OP_SBFM;
        } else {
            selected_2 = A64_OP_UBFM;
        }
        a64_record_emit_bitfield(e, selected_2, 1, rd, rs, 0, 15);
    } break;
    case 4:
        if (sgn)
            a64_record_emit_bitfield(e, A64_OP_SBFM, 1, rd, rs, 0, 31);
        else
            a64_record_emit_three_registers(e, A64_OP_MOV, 0, rd, rs, 0);
        break;
    default:
        a64_record_emit_move(e, 1, rd, rs);
    }
}

VPRIV codegen_value fold_int_bin(codegen_context *e, int op,
                                 cc::ast_qualified_type ot,
                                 cc::ast_qualified_type rt, i128 l, i128 r,
                                 bool *ok)
{
    cc::Context *c = e->compile_context;
    bool sg = codegen_type_is_signed(c, ot);
    i128 v = 0;
    u128 ul = static_cast<u128>(codegen_integer_truncate(c, l, ot)),
         ur = static_cast<u128>(codegen_integer_truncate(c, r, ot));

    if (!sg && codegen_type_size(c, ot) < 16) {
        ul = static_cast<u128>(codegen_integer_truncate(c, l, ot)) &
             ((static_cast<u128>(1) << (codegen_type_size(c, ot) * 8)) - 1);
        ur = static_cast<u128>(codegen_integer_truncate(c, r, ot)) &
             ((static_cast<u128>(1) << (codegen_type_size(c, ot) * 8)) - 1);
    }
    *ok = true;
    switch (op) {
    case lex::LEX_TOKEN_PLUS:
        v = static_cast<i128>(static_cast<u128>(l) + static_cast<u128>(r));
        break;
    case lex::LEX_TOKEN_MINUS:
        v = static_cast<i128>(static_cast<u128>(l) - static_cast<u128>(r));
        break;
    case lex::LEX_TOKEN_STAR:
        v = static_cast<i128>(static_cast<u128>(l) * static_cast<u128>(r));
        break;
    case lex::LEX_TOKEN_SLASH:
    case lex::LEX_TOKEN_PERCENT:
        if (r == 0 || (sg && r == -1)) {
            *ok = false;
            return codegen_value_none();
        }
        if (sg) {
            if (op == lex::LEX_TOKEN_SLASH) {
                v = l / r;
            } else {
                v = l % r;
            }
        } else
            v = static_cast<i128>(op == lex::LEX_TOKEN_SLASH ? ul / ur
                                                             : ul % ur);
        break;
    case lex::LEX_TOKEN_LESS_LESS:
        if (r < 0 || static_cast<uint64_t>(r) >= codegen_type_size(c, rt) * 8) {
            *ok = false;
            return codegen_value_none();
        }
        v = static_cast<i128>(static_cast<u128>(l) << r);
        break;
    case lex::LEX_TOKEN_GREATER_GREATER:
        if (r < 0 || static_cast<uint64_t>(r) >= codegen_type_size(c, rt) * 8) {
            *ok = false;
            return codegen_value_none();
        }
        if (codegen_type_is_signed(c, rt)) {
            v = codegen_integer_truncate(c, l, rt) >> r;
        } else {
            v = static_cast<i128>(ul >> r);
        }
        break;
    case lex::LEX_TOKEN_AMPERSAND:
        v = l & r;
        break;
    case lex::LEX_TOKEN_PIPE:
        v = l | r;
        break;
    case lex::LEX_TOKEN_CARET:
        v = l ^ r;
        break;
    case lex::LEX_TOKEN_LESS: {
        if (sg) {
            v = static_cast<i128>(codegen_integer_truncate(c, l, ot) <
                                  codegen_integer_truncate(c, r, ot));
        } else {
            v = static_cast<i128>(ul < ur);
        }
    } break;
    case lex::LEX_TOKEN_LESS_EQUAL: {
        if (sg) {
            v = static_cast<i128>(codegen_integer_truncate(c, l, ot) <=
                                  codegen_integer_truncate(c, r, ot));
        } else {
            v = static_cast<i128>(ul <= ur);
        }
    } break;
    case lex::LEX_TOKEN_GREATER: {
        if (sg) {
            v = static_cast<i128>(codegen_integer_truncate(c, l, ot) >
                                  codegen_integer_truncate(c, r, ot));
        } else {
            v = static_cast<i128>(ul > ur);
        }
    } break;
    case lex::LEX_TOKEN_GREATER_EQUAL: {
        if (sg) {
            v = static_cast<i128>(codegen_integer_truncate(c, l, ot) >=
                                  codegen_integer_truncate(c, r, ot));
        } else {
            v = static_cast<i128>(ul >= ur);
        }
    } break;
    case lex::LEX_TOKEN_EQUAL_EQUAL:
        v = ul == ur;
        break;
    case lex::LEX_TOKEN_EXCLAMATION_EQUAL:
        v = ul != ur;
        break;
    default:
        *ok = false;
        return codegen_value_none();
    }
    return codegen_value_constant(codegen_integer_truncate(c, v, rt));
}

static int cmp_cond(int op, bool sg)
{
    switch (op) {
    case lex::LEX_TOKEN_EQUAL_EQUAL:
        return A64_CONDITION_EQ;
    case lex::LEX_TOKEN_EXCLAMATION_EQUAL:
        return A64_CONDITION_NE;
    case lex::LEX_TOKEN_LESS: {
        if (sg) {
            return A64_CONDITION_LT;
        } else {
            return A64_CONDITION_LO;
        }
    }
    case lex::LEX_TOKEN_LESS_EQUAL: {
        if (sg) {
            return A64_CONDITION_LE;
        } else {
            return A64_CONDITION_LS;
        }
    }
    case lex::LEX_TOKEN_GREATER: {
        if (sg) {
            return A64_CONDITION_GT;
        } else {
            return A64_CONDITION_HI;
        }
    }
    default: {
        if (sg) {
            return A64_CONDITION_GE;
        } else {
            return A64_CONDITION_HS;
        }
    }
    }
}

/* compare a with b (width x); returns the condition for "op is true" */
VPRIV int emit_cmp(codegen_context *e, int op, int x, bool sg, codegen_value *a,
                   codegen_value *b)
{
    int ra = toreg(e, a);

    if (b->kind == CODEGEN_VALUE_CONSTANT && b->integer >= -4095 &&
        b->integer <= 4095) {
        if (b->integer < 0)
            a64_record_emit_immediate(e, A64_OP_ADDSI, x, ZR, ra,
                                      static_cast<int64_t>(-b->integer));
        else
            a64_record_emit_immediate(e, A64_OP_SUBSI, x, ZR, ra,
                                      static_cast<int64_t>(b->integer));
    } else {
        int rb = toreg(e, b);

        a64_record_emit_three_registers(e, A64_OP_SUBS, x, ZR, ra, rb);
    }
    return cmp_cond(op, sg);
}

/* 128-bit compare: returns the condition */
VPRIV int emit_cmp2(codegen_context *e, int op, bool sg, codegen_value *a,
                    codegen_value *b)
{
    toreg2(e, a, sg);
    toreg2(e, b, sg);
    if (op == lex::LEX_TOKEN_EQUAL_EQUAL ||
        op == lex::LEX_TOKEN_EXCLAMATION_EQUAL) {
        a64_record_emit_three_registers(e, A64_OP_EOR, 1, a->register_number,
                                        a->register_number, b->register_number);
        a64_record_emit_three_registers(e, A64_OP_EOR, 1, a->register_high,
                                        a->register_high, b->register_high);
        a64_record_emit_three_registers(e, A64_OP_ORR, 1, a->register_number,
                                        a->register_number, a->register_high);
        a64_record_emit_three_registers(e, A64_OP_SUBS, 1, ZR,
                                        a->register_number, ZR);
        if (op == lex::LEX_TOKEN_EQUAL_EQUAL) {
            return A64_CONDITION_EQ;
        } else {
            return A64_CONDITION_NE;
        }
    }
    if (op == lex::LEX_TOKEN_GREATER || op == lex::LEX_TOKEN_LESS_EQUAL) {
        codegen_value t = *a;

        *a = *b;
        *b = t;
        if (op == lex::LEX_TOKEN_GREATER) {
            op = lex::LEX_TOKEN_LESS;
        } else {
            op = lex::LEX_TOKEN_GREATER_EQUAL;
        }
    }
    a64_record_emit_three_registers(e, A64_OP_SUBS, 1, ZR, a->register_number,
                                    b->register_number);
    a64_record_emit_three_registers(e, A64_OP_SBCS, 1, ZR, a->register_high,
                                    b->register_high);
    return cmp_cond(op, sg);
}

/* ---------------- truth tests ---------------- */

/* branch to l if (v != 0) == nz; consumes v.  Returns the constant truth or -1. */
VPRIV int test_zero(codegen_context *e, codegen_value *v,
                    cc::ast_qualified_type t, uint32_t l, bool nz)
{
    cc::Context *c = e->compile_context;
    uint64_t sz = codegen_type_size(c, t);
    int r;

    if (codegen_type_is_bitint_big(c, t)) {
        *v = a64_bigbool(e, *v, t);
        t = codegen_type_primitive(cc::AST_TYPE_INT);
        sz = 4;
    }
    if (KIND(c, t) == cc::AST_TYPE_FLOAT16 ||
        KIND(c, t) == cc::AST_TYPE_BFLOAT16) {
        *v = f_tobool(e, *v, t);
        t = codegen_type_primitive(cc::AST_TYPE_INT);
        sz = 4;
    }
    if (v->kind == CODEGEN_VALUE_CONSTANT || v->kind == CODEGEN_VALUE_ADDRESS) {
        bool truth = v->kind == CODEGEN_VALUE_ADDRESS || v->integer != 0;

        if (truth == nz)
            a64_jump_emit(e, l);
        return truth;
    }
    if (v->kind == CODEGEN_VALUE_NONE)
        return -1;
    if (codegen_type_is_long_double(c, t)) {
        *v = ld_compare(e, lex::LEX_TOKEN_EXCLAMATION_EQUAL, t, *v,
                        codegen_value_constant(0));
        t = codegen_type_primitive(cc::AST_TYPE_INT);
        sz = 4;
    }
    if (codegen_type_is_float(c, t)) {
        int d = fpk(e, t),
            cond = f_cmp(e, lex::LEX_TOKEN_EXCLAMATION_EQUAL, d, v, nullptr);

        int cond_2;
        if (nz) {
            cond_2 = cond;
        } else {
            cond_2 = A64_CONDITION_EQ;
        }
        a64_branch_condition_emit(e, cond_2, l);
        val_free(e, v);
        return -1;
    }
    if (v->kind == CODEGEN_VALUE_REGISTER_PAIR) {
        a64_record_emit_three_registers(e, A64_OP_ORR, 1, R_X16,
                                        v->register_number, v->register_high);
        a64_branch_compare_zero_emit(e, nz, 1, R_X16, l);
        val_free(e, v);
        return -1;
    }
    r = v->register_number;
    {
        int cond = a64_record_condition_set_last(e, v);

        if (cond >= 0) {
            e->record_count--;
            int cond_3;
            if (nz) {
                cond_3 = cond;
            } else {
                cond_3 = cond ^ 1;
            }
            a64_branch_condition_emit(e, cond_3, l);
            val_free(e, v);
            return -1;
        }
    }
    if (codegen_type_is_pointer(c, t) || sz == 8) {
        a64_branch_compare_zero_emit(e, nz, 1, r, l);
    } else if (sz == 4) {
        a64_branch_compare_zero_emit(e, nz, 0, r, l);
    } else {
        int64_t selected;
        if (sz == 2) {
            selected = 0xffff;
        } else {
            selected = 0xff;
        }
        a64_record_emit_immediate(e, A64_OP_ANDSI, 0, ZR, r, selected);
        int cond_4;
        if (nz) {
            cond_4 = A64_CONDITION_NE;
        } else {
            cond_4 = A64_CONDITION_EQ;
        }
        a64_branch_condition_emit(e, cond_4, l);
    }
    val_free(e, v);
    return -1;
}

/* v as 0/1 (int) */
VPRIV codegen_value tobool(codegen_context *e, codegen_value v,
                           cc::ast_qualified_type t)
{
    cc::Context *c = e->compile_context;
    uint64_t sz = codegen_type_size(c, t);
    int r;

    if (codegen_type_is_bitint_big(c, t))
        return a64_bigbool(e, v, t);
    if (codegen_type_is_float(c, t))
        return f_tobool(e, v, t);
    if (v.kind == CODEGEN_VALUE_CONSTANT)
        return codegen_value_constant(v.integer != 0);
    if (v.kind == CODEGEN_VALUE_ADDRESS)
        return codegen_value_constant(1);
    if (v.kind == CODEGEN_VALUE_REGISTER_PAIR) {
        a64_record_emit_three_registers(e, A64_OP_ORR, 1, v.register_number,
                                        v.register_number, v.register_high);
        tfree(e, v.register_high);
        v = codegen_value_register(v.register_number);
        sz = 8;
    }
    r = toreg(e, &v);
    if (KIND(c, t) == cc::AST_TYPE_BOOL ||
        a64_record_condition_set_last(e, &v) >= 0)
        return v;
    if (codegen_type_is_pointer(c, t) || sz == 8)
        a64_record_emit_three_registers(e, A64_OP_SUBS, 1, ZR, r, ZR);
    else if (sz == 4)
        a64_record_emit_three_registers(e, A64_OP_SUBS, 0, ZR, r, ZR);
    else
        a64_record_emit_immediate(e, A64_OP_ANDSI, 0, ZR, r,
                                  sz == 2 ? 0xffff : 0xff);
    a64_record_emit_condition_set(e, r, A64_CONDITION_NE);
    return v;
}

/* ---------------- casts ---------------- */

VPRIV codegen_value cast(codegen_context *e, codegen_value v,
                         cc::ast_qualified_type from, cc::ast_qualified_type to,
                         int kind)
{
    cc::Context *c = e->compile_context;
    uint64_t fs = codegen_type_size(c, from), ts = codegen_type_size(c, to);

    if ((codegen_type_is_bitint_big(c, from) ||
         codegen_type_is_bitint_big(c, to)) &&
        kind != cc::AST_CAST_VOID) {
        if (kind == cc::AST_CAST_BOOL)
            return tobool(e, v, from);
        if (codegen_type_is_float(c, from) || codegen_type_is_float(c, to))
            codegen_fatal_report(
                e, 0,
                "arbitrary-width ARM floating conversion is not supported yet");
        return a64_bigcvt(e, v, from, to);
    }
    if ((codegen_type_is_float(c, from) || codegen_type_is_float(c, to)) &&
        kind != cc::AST_CAST_VOID)
        return f_cast(e, v, from, to);
    switch (kind) {
    case cc::AST_CAST_NOP:
    case cc::AST_CAST_POINTER_TO_POINTER:
        if (v.kind == CODEGEN_VALUE_CONSTANT && !codegen_type_is_pointer(c, to))
            v.integer = codegen_integer_truncate(c, v.integer, to);
        return v;
    case cc::AST_CAST_BOOL:
        return tobool(e, v, from);
    case cc::AST_CAST_NULL_POINTER:
        val_free(e, &v);
        return codegen_value_constant(0);
    case cc::AST_CAST_INTEGER:
    case cc::AST_CAST_POINTER_TO_INTEGER:
    case cc::AST_CAST_INTEGER_TO_POINTER:
        if (v.kind == CODEGEN_VALUE_CONSTANT) {
            if (kind == cc::AST_CAST_INTEGER_TO_POINTER)
                return codegen_value_constant(
                    static_cast<i128>(static_cast<uint64_t>(
                        codegen_integer_truncate(c, v.integer, from))));
            return codegen_value_constant(codegen_integer_truncate(
                c, v.integer,
                kind == cc::AST_CAST_POINTER_TO_INTEGER && ts == 16
                    ? codegen_type_primitive(cc::AST_TYPE_UINT128)
                    : to));
        }
        if (v.kind == CODEGEN_VALUE_ADDRESS) {
            if (ts == 8)
                return v;
            toreg(e, &v);
        }
        if (v.kind == CODEGEN_VALUE_NONE)
            return v;
        if (ts == 16 && fs < 16) {
            bool sg =
                kind == cc::AST_CAST_INTEGER && codegen_type_is_signed(c, from);
            int r = toreg(e, &v);

            if (fs < 8)
                extend(e, r, r, static_cast<int>(fs), sg);
            toreg2(e, &v, sg);
            return v;
        }
        if (fs == 16 && ts < 16) {
            if (v.kind == CODEGEN_VALUE_REGISTER_PAIR) {
                tfree(e, v.register_high);
                v = codegen_value_register(v.register_number);
            }
            return v;
        }
        if (ts > fs && a64_record_condition_set_last(e, &v) <
                           0) { /* a cset's 0/1 is already extended */
            int r = toreg(e, &v);

            extend(e, r, r, static_cast<int>(fs),
                   kind != cc::AST_CAST_POINTER_TO_INTEGER &&
                       codegen_type_is_signed(c, from));
        }
        return v;
    case cc::AST_CAST_VOID:
        val_free(e, &v);
        return codegen_value_none();
    default:
        return v;
    }
}

/* ---------------- arithmetic ---------------- */

VPRIV void shift_imm(codegen_context *e, int op, int x, int rd, int rn, int k)
{
    int w;
    if (x) {
        w = 64;
    } else {
        w = 32;
    }

    k &= w - 1;
    if (op == lex::LEX_TOKEN_LESS_LESS)
        a64_record_emit_bitfield(e, A64_OP_UBFM, x, rd, rn, (w - k) % w,
                                 w - 1 - k);
    else if (op == A64_OP_ASRV)
        a64_record_emit_bitfield(e, A64_OP_SBFM, x, rd, rn, k, w - 1);
    else
        a64_record_emit_bitfield(e, A64_OP_UBFM, x, rd, rn, k, w - 1);
}

VPRIV codegen_value arith(codegen_context *e, int op, cc::ast_qualified_type ty,
                          codegen_value a, codegen_value b)
{
    cc::Context *c = e->compile_context;
    int x = X(c, ty), ra, rb;
    bool sg = codegen_type_is_signed(c, ty);

    /* commutative: constant on the right */
    if (a.kind == CODEGEN_VALUE_CONSTANT && b.kind != CODEGEN_VALUE_CONSTANT &&
        (op == lex::LEX_TOKEN_PLUS || op == lex::LEX_TOKEN_STAR ||
         op == lex::LEX_TOKEN_AMPERSAND || op == lex::LEX_TOKEN_PIPE ||
         op == lex::LEX_TOKEN_CARET)) {
        codegen_value t = a;

        a = b;
        b = t;
    }
    if (b.kind == CODEGEN_VALUE_CONSTANT) {
        int id = em_bin_identity(c, ty, op, b.integer);

        if (id == EM_ID_LEFT) {
            if (a.kind == CODEGEN_VALUE_CONSTANT)
                return codegen_value_constant(
                    codegen_integer_truncate(c, a.integer, ty));
            /* A 32-bit operation clears high bits even after a lazy narrowing cast. */
            if (!x) {
                ra = toreg(e, &a);
                extend(e, ra, ra, 4, false);
            }
            return a;
        }
        if (id == EM_ID_ZERO || id == EM_ID_ONES) {
            val_free(e, &a);
            return codegen_value_constant(
                id == EM_ID_ZERO ? 0 : codegen_integer_truncate(c, -1, ty));
        }
        if (e->unit->options->opt && !e->unit->cleanups_disabled &&
            em_xor_not(c, ty, op, b.integer)) {
            ra = toreg(e, &a);
            a64_record_emit_three_registers(e, A64_OP_ORN, x, ra, ZR, ra);
            return a;
        }

        if (e->unit->options->opt && !e->unit->cleanups_disabled &&
            (op == lex::LEX_TOKEN_SLASH || op == lex::LEX_TOKEN_PERCENT)) {
            em_udivconst_recipe recipe;
            em_sdivconst_recipe signed_recipe;

            /* All unsigned32 recipes fit <=12 baseline instructions, including
			 * normalization, two-word constant construction and remainder. */
            if (em_udivconst(c, ty, op, b.integer, &recipe) &&
                a64_udivconst_ok(e, a, &recipe))
                return a64_udivconst(e, a, &recipe);
            if (em_sdivconst(c, ty, op, b.integer, &signed_recipe) &&
                a64_sdivconst_ok(e, a, &signed_recipe))
                return a64_sdivconst(e, a, &signed_recipe);
        }
        {
            em_sdivpow2_recipe recipe;

            if (em_sdivpow2(c, ty, op, b.integer, &recipe))
                return a64_sdivpow2(e, a, &recipe);
        }
        em_divpow2(c, ty, &op, &b.integer);
    }
    ra = toreg(e, &a);
    if (b.kind == CODEGEN_VALUE_CONSTANT) {
        int64_t k = static_cast<int64_t>(b.integer);
        uint64_t m;
        if (x) {
            m = static_cast<uint64_t>(k);
        } else {
            m = static_cast<uint32_t>(k);
        }

        switch (op) {
        case lex::LEX_TOKEN_PLUS: {
            int64_t selected;
            if (x) {
                selected = k;
            } else {
                selected = static_cast<int32_t>(k);
            }
            a64_record_emit_immediate(e, A64_OP_ADDI, x, ra, ra, selected);
        }
            return a;
        case lex::LEX_TOKEN_MINUS: {
            int64_t selected_2;
            if (x) {
                selected_2 = k;
            } else {
                selected_2 = static_cast<int32_t>(k);
            }
            a64_record_emit_immediate(e, A64_OP_SUBI, x, ra, ra, selected_2);
        }
            return a;
        case lex::LEX_TOKEN_STAR:
            if (a64_mulconst(e, ty, ra, b.integer))
                return a;
            if (m && !(m & (m - 1))) {
                shift_imm(e, lex::LEX_TOKEN_LESS_LESS, x, ra, ra,
                          __builtin_ctzll(m));
                return a;
            }
            break;
        case lex::LEX_TOKEN_AMPERSAND:
        case lex::LEX_TOKEN_PIPE:
        case lex::LEX_TOKEN_CARET:
            if (a64_logical_immediate_is_encodable(m, x)) {
                int selected_3;
                if (op == lex::LEX_TOKEN_AMPERSAND) {
                    selected_3 = A64_OP_ANDI;
                } else if (op == lex::LEX_TOKEN_PIPE) {
                    selected_3 = A64_OP_ORRI;
                } else {
                    selected_3 = A64_OP_EORI;
                }
                a64_record_emit_immediate(e, selected_3, x, ra, ra,
                                          static_cast<int64_t>(m));
                return a;
            }
            if (op == lex::LEX_TOKEN_AMPERSAND && m == 0) {
                a64_record_emit_move_immediate(e, x, ra, 0);
                return a;
            }
            if ((op == lex::LEX_TOKEN_PIPE || op == lex::LEX_TOKEN_CARET) &&
                m == 0)
                return a;
            break;
        case lex::LEX_TOKEN_LESS_LESS:
            shift_imm(e, lex::LEX_TOKEN_LESS_LESS, x, ra, ra,
                      static_cast<int>(k));
            return a;
        case lex::LEX_TOKEN_GREATER_GREATER: {
            int selected_4;
            if (sg) {
                selected_4 = A64_OP_ASRV;
            } else {
                selected_4 = A64_OP_LSRV;
            }
            shift_imm(e, selected_4, x, ra, ra, static_cast<int>(k));
        }
            return a;
        }
    }
    rb = toreg(e, &b);
    switch (op) {
    case lex::LEX_TOKEN_PLUS:
        a64_record_emit_three_registers(e, A64_OP_ADD, x, ra, ra, rb);
        break;
    case lex::LEX_TOKEN_MINUS:
        a64_record_emit_three_registers(e, A64_OP_SUB, x, ra, ra, rb);
        break;
    case lex::LEX_TOKEN_STAR:
        a64_record_emit_four_registers(e, A64_OP_MADD, x, ra, ra, rb, ZR);
        break;
    case lex::LEX_TOKEN_SLASH: {
        int selected_5;
        if (sg) {
            selected_5 = A64_OP_SDIV;
        } else {
            selected_5 = A64_OP_UDIV;
        }
        a64_record_emit_three_registers(e, selected_5, x, ra, ra, rb);
    } break;
    case lex::LEX_TOKEN_PERCENT: {
        int selected_6;
        if (sg) {
            selected_6 = A64_OP_SDIV;
        } else {
            selected_6 = A64_OP_UDIV;
        }
        a64_record_emit_three_registers(e, selected_6, x, R_X16, ra, rb);
    }
        a64_record_emit_four_registers(e, A64_OP_MSUB, x, ra, R_X16, rb, ra);
        break;
    case lex::LEX_TOKEN_AMPERSAND:
        a64_record_emit_three_registers(e, A64_OP_AND, x, ra, ra, rb);
        break;
    case lex::LEX_TOKEN_PIPE:
        a64_record_emit_three_registers(e, A64_OP_ORR, x, ra, ra, rb);
        break;
    case lex::LEX_TOKEN_CARET:
        a64_record_emit_three_registers(e, A64_OP_EOR, x, ra, ra, rb);
        break;
    case lex::LEX_TOKEN_LESS_LESS:
        a64_record_emit_three_registers(e, A64_OP_LSLV, x, ra, ra, rb);
        break;
    case lex::LEX_TOKEN_GREATER_GREATER: {
        int selected_7;
        if (sg) {
            selected_7 = A64_OP_ASRV;
        } else {
            selected_7 = A64_OP_LSRV;
        }
        a64_record_emit_three_registers(e, selected_7, x, ra, ra, rb);
    } break;
    default:
        codegen_fatal_report(e, 0, "unsupported operator %d", op);
    }
    tfree(e, rb);
    return a;
}

/* 128-bit arithmetic on register pairs */
VPRIV codegen_value arith2(codegen_context *e, int op,
                           cc::ast_qualified_type ty, codegen_value a,
                           codegen_value b)
{
    cc::Context *c = e->compile_context;
    bool sg = codegen_type_is_signed(c, ty);

    if (op == lex::LEX_TOKEN_LESS_LESS ||
        op == lex::LEX_TOKEN_GREATER_GREATER) {
        if (b.kind == CODEGEN_VALUE_CONSTANT) {
            int k = static_cast<int>(b.integer & 127);

            toreg2(e, &a, sg);
            if (k == 0)
                return a;
            if (op == lex::LEX_TOKEN_LESS_LESS) {
                if (k >= 64) {
                    shift_imm(e, lex::LEX_TOKEN_LESS_LESS, 1, a.register_high,
                              a.register_number, k - 64);
                    a64_record_emit_move_immediate(e, 1, a.register_number, 0);
                } else {
                    shift_imm(e, lex::LEX_TOKEN_LESS_LESS, 1, a.register_high,
                              a.register_high, k);
                    shift_imm(e, A64_OP_LSRV, 1, R_X16, a.register_number,
                              64 - k);
                    a64_record_emit_three_registers(e, A64_OP_ORR, 1,
                                                    a.register_high,
                                                    a.register_high, R_X16);
                    shift_imm(e, lex::LEX_TOKEN_LESS_LESS, 1, a.register_number,
                              a.register_number, k);
                }
            } else {
                if (k >= 64) {
                    int selected;
                    if (sg) {
                        selected = A64_OP_ASRV;
                    } else {
                        selected = A64_OP_LSRV;
                    }
                    shift_imm(e, selected, 1, a.register_number,
                              a.register_high, k - 64);
                    if (sg)
                        shift_imm(e, A64_OP_ASRV, 1, a.register_high,
                                  a.register_high, 63);
                    else
                        a64_record_emit_move_immediate(e, 1, a.register_high,
                                                       0);
                } else {
                    shift_imm(e, A64_OP_LSRV, 1, a.register_number,
                              a.register_number, k);
                    shift_imm(e, lex::LEX_TOKEN_LESS_LESS, 1, R_X16,
                              a.register_high, 64 - k);
                    a64_record_emit_three_registers(e, A64_OP_ORR, 1,
                                                    a.register_number,
                                                    a.register_number, R_X16);
                    int selected_2;
                    if (sg) {
                        selected_2 = A64_OP_ASRV;
                    } else {
                        selected_2 = A64_OP_LSRV;
                    }
                    shift_imm(e, selected_2, 1, a.register_high,
                              a.register_high, k);
                }
            }
            return a;
        }
        {
            /* variable shift: both halves, then select on bit 6 of the count */
            int n, t1, t2, t3;

            toreg2(e, &a, sg);
            n = toreg(e, &b);
            t1 = treg(e), t2 = treg(e), t3 = treg(e);
            if (op == lex::LEX_TOKEN_LESS_LESS) {
                shift_imm(e, A64_OP_LSRV, 1, t1, a.register_number, 1);
                a64_record_emit_three_registers(e, A64_OP_ORN, 0, t2, ZR, n);
                a64_record_emit_three_registers(e, A64_OP_LSLV, 1, t3,
                                                a.register_high, n);
                a64_record_emit_three_registers(e, A64_OP_LSRV, 1, t1, t1, t2);
                a64_record_emit_three_registers(e, A64_OP_ORR, 1, t1, t3,
                                                t1); /* high, n < 64 */
                a64_record_emit_three_registers(
                    e, A64_OP_LSLV, 1, t2, a.register_number, n); /* low << n */
                a64_record_emit_immediate(e, A64_OP_ANDSI, 1, ZR, n, 64);
                a64_record_emit_three_registers_shifted(e, A64_OP_CSEL, 1,
                                                        a.register_high, t2, t1,
                                                        A64_CONDITION_NE, 0);
                a64_record_emit_three_registers_shifted(
                    e, A64_OP_CSEL, 1, a.register_number, ZR, t2,
                    A64_CONDITION_NE, 0);
            } else {
                shift_imm(e, lex::LEX_TOKEN_LESS_LESS, 1, t1, a.register_high,
                          1);
                a64_record_emit_three_registers(e, A64_OP_ORN, 0, t2, ZR, n);
                a64_record_emit_three_registers(e, A64_OP_LSRV, 1, t3,
                                                a.register_number, n);
                a64_record_emit_three_registers(e, A64_OP_LSLV, 1, t1, t1, t2);
                a64_record_emit_three_registers(e, A64_OP_ORR, 1, t1, t1,
                                                t3); /* low, n < 64 */
                int selected_3;
                if (sg) {
                    selected_3 = A64_OP_ASRV;
                } else {
                    selected_3 = A64_OP_LSRV;
                }
                a64_record_emit_three_registers(
                    e, selected_3, 1, t2, a.register_high, n); /* high >> n */
                if (sg)
                    shift_imm(e, A64_OP_ASRV, 1, t3, a.register_high, 63);
                a64_record_emit_immediate(e, A64_OP_ANDSI, 1, ZR, n, 64);
                a64_record_emit_three_registers_shifted(
                    e, A64_OP_CSEL, 1, a.register_number, t2, t1,
                    A64_CONDITION_NE, 0);
                int selected_4;
                if (sg) {
                    selected_4 = t3;
                } else {
                    selected_4 = ZR;
                }
                a64_record_emit_three_registers_shifted(
                    e, A64_OP_CSEL, 1, a.register_high, selected_4, t2,
                    A64_CONDITION_NE, 0);
            }
            tfree(e, t1), tfree(e, t2), tfree(e, t3);
            val_free(e, &b);
            return a;
        }
    }
    if (op == lex::LEX_TOKEN_SLASH || op == lex::LEX_TOKEN_PERCENT) {
        codegen_value args[2] = {a, b};
        cc::ast_qualified_type tys[2] = {ty, ty};
        int fn;
        if (op == lex::LEX_TOKEN_SLASH) {
            if (sg) {
                fn = CODEGEN_LIBRARY_DIVTI3;
            } else {
                fn = CODEGEN_LIBRARY_UDIVTI3;
            }
        } else if (sg) {
            fn = CODEGEN_LIBRARY_MODTI3;
        } else {
            fn = CODEGEN_LIBRARY_UMODTI3;
        }

        return call_named(e, CODEGEN_FIXED_REFERENCE(fn), args, tys, 2, ty,
                          false);
    }
    toreg2(e, &a, sg);
    toreg2(e, &b, sg);
    switch (op) {
    case lex::LEX_TOKEN_PLUS:
        a64_record_emit_three_registers(e, A64_OP_ADDS, 1, a.register_number,
                                        a.register_number, b.register_number);
        a64_record_emit_three_registers(e, A64_OP_ADC, 1, a.register_high,
                                        a.register_high, b.register_high);
        break;
    case lex::LEX_TOKEN_MINUS:
        a64_record_emit_three_registers(e, A64_OP_SUBS, 1, a.register_number,
                                        a.register_number, b.register_number);
        a64_record_emit_three_registers(e, A64_OP_SBC, 1, a.register_high,
                                        a.register_high, b.register_high);
        break;
    case lex::LEX_TOKEN_AMPERSAND:
        a64_record_emit_three_registers(e, A64_OP_AND, 1, a.register_number,
                                        a.register_number, b.register_number);
        a64_record_emit_three_registers(e, A64_OP_AND, 1, a.register_high,
                                        a.register_high, b.register_high);
        break;
    case lex::LEX_TOKEN_PIPE:
        a64_record_emit_three_registers(e, A64_OP_ORR, 1, a.register_number,
                                        a.register_number, b.register_number);
        a64_record_emit_three_registers(e, A64_OP_ORR, 1, a.register_high,
                                        a.register_high, b.register_high);
        break;
    case lex::LEX_TOKEN_CARET:
        a64_record_emit_three_registers(e, A64_OP_EOR, 1, a.register_number,
                                        a.register_number, b.register_number);
        a64_record_emit_three_registers(e, A64_OP_EOR, 1, a.register_high,
                                        a.register_high, b.register_high);
        break;
    case lex::LEX_TOKEN_STAR:
        /* hi = umulh(alo, blo) + alo * bhi + ahi * blo; lo = alo * blo */
        a64_record_emit_three_registers(e, A64_OP_UMULH, 1, R_X16,
                                        a.register_number, b.register_number);
        a64_record_emit_four_registers(e, A64_OP_MADD, 1, R_X16,
                                       a.register_number, b.register_high,
                                       R_X16);
        a64_record_emit_four_registers(e, A64_OP_MADD, 1, a.register_high,
                                       a.register_high, b.register_number,
                                       R_X16);
        a64_record_emit_four_registers(e, A64_OP_MADD, 1, a.register_number,
                                       a.register_number, b.register_number,
                                       ZR);
        break;
    default:
        codegen_fatal_report(e, 0, "unsupported 128-bit operator %d", op);
    }
    val_free(e, &b);
    return a;
}

/* The top storage limb is extended from the declared precision. */
static void a64_bignorm(codegen_context *e, cc::ast_qualified_type t, int r)
{
    unsigned bits = T(e->compile_context, t)->n & 63;
    if (bits)
        a64_record_emit_bitfield(e,
                                 codegen_type_is_signed(e->compile_context, t)
                                     ? A64_OP_SBFM
                                     : A64_OP_UBFM,
                                 1, r, r, 0, static_cast<int>(bits - 1));
}

static codegen_value a64_bigslot(codegen_context *e, int64_t sl)
{
    codegen_lvalue l = {.kind = CODEGEN_LVALUE_FRAME, .offset = sl};
    return laddr(e, &l);
}

VPRIV codegen_value a64_bigconst(codegen_context *e, cc::ast_qualified_type t,
                                 const uint32_t *words, i128 small)
{
    unsigned count =
        static_cast<unsigned>(codegen_type_size(e->compile_context, t) / 8);
    int64_t sl = a64_frame_slot_allocate(e, count * 8, 8);
    int r = treg(e);
    for (unsigned i = 0; i < count; i++) {
        uint64_t bits;
        if (words) {
            bits = static_cast<uint64_t>(words[2 * i]) |
                   static_cast<uint64_t>(words[2 * i + 1]) << 32;
        } else if (i < 2) {
            bits = static_cast<uint64_t>(static_cast<u128>(small) >> (64 * i));
        } else if (small < 0) {
            bits = UINT64_MAX;
        } else {
            bits = 0;
        }
        a64_record_emit_move_immediate(e, 1, r, static_cast<int64_t>(bits));
        if (i + 1 == count)
            a64_bignorm(e, t, r);
        a64_record_emit_memory(e, A64_OP_ST, 3, 0, r, A64_REGISTER_FRAME,
                               sl + 8 * i);
    }
    tfree(e, r);
    return a64_bigslot(e, sl);
}

VPRIV codegen_value a64_bigcopy(codegen_context *e, codegen_value v,
                                cc::ast_qualified_type t)
{
    unsigned count =
        static_cast<unsigned>(codegen_type_size(e->compile_context, t) / 8);
    int64_t sl = a64_frame_slot_allocate(e, count * 8, 8);
    int p = toreg(e, &v), r = treg(e);
    for (unsigned i = 0; i < count; i++) {
        a64_record_emit_memory(e, A64_OP_LD, 3, 0, r, p, 8 * i);
        if (i + 1 == count)
            a64_bignorm(e, t, r);
        a64_record_emit_memory(e, A64_OP_ST, 3, 0, r, A64_REGISTER_FRAME,
                               sl + 8 * i);
    }
    tfree(e, r);
    val_free(e, &v);
    return a64_bigslot(e, sl);
}

VPRIV codegen_value a64_bigcvt(codegen_context *e, codegen_value v,
                               cc::ast_qualified_type from,
                               cc::ast_qualified_type to)
{
    cc::Context *c = e->compile_context;
    bool src = codegen_type_is_bitint_big(c, from),
         dst = codegen_type_is_bitint_big(c, to);
    if (src && AST_QUALIFIED_TYPE_UNQUALIFIED(from) ==
                   AST_QUALIFIED_TYPE_UNQUALIFIED(to))
        return v;
    if (!dst) {
        int p = toreg(e, &v), lo = treg(e);
        a64_record_emit_memory(e, A64_OP_LD, 3, 0, lo, p, 0);
        if (codegen_type_is_wide(c, to)) {
            int hi = treg(e);
            a64_record_emit_memory(e, A64_OP_LD, 3, 0, hi, p, 8);
            val_free(e, &v);
            return VCC_LITERAL(
                codegen_value, .kind = CODEGEN_VALUE_REGISTER_PAIR,
                .register_number = (uint8_t)lo, .register_high = (uint8_t)hi);
        }
        val_free(e, &v);
        if (codegen_type_size(c, to) < 8)
            extend(e, lo, lo, static_cast<int>(codegen_type_size(c, to)),
                   codegen_type_is_signed(c, to));
        return codegen_value_register(lo);
    }
    if (!src && v.kind == CODEGEN_VALUE_CONSTANT &&
        (codegen_type_is_signed(c, from) || v.integer >= 0))
        return a64_bigconst(e, to, nullptr,
                            codegen_integer_truncate(c, v.integer, from));
    unsigned count = static_cast<unsigned>(codegen_type_size(c, to) / 8);
    unsigned source;
    if (src) {
        source = static_cast<unsigned>(codegen_type_size(c, from) / 8);
    } else if (codegen_type_is_wide(c, from)) {
        source = 2;
    } else {
        source = 1;
    }
    int64_t sl = a64_frame_slot_allocate(e, count * 8, 8);
    int value = treg(e), fill = treg(e);
    if (src) {
        toreg(e, &v);
        a64_record_emit_memory(e, A64_OP_LD, 3, 0, fill, v.register_number,
                               8 * (source - 1));
    } else {
        if (source == 2)
            toreg2(e, &v, codegen_type_is_signed(c, from));
        else
            toreg(e, &v);
        int selected;
        if (source == 2) {
            selected = static_cast<int>(v.register_high);
        } else {
            selected = static_cast<int>(v.register_number);
        }
        a64_record_emit_move(e, 1, fill, selected);
        if (codegen_type_size(c, from) < 8)
            extend(e, fill, fill, static_cast<int>(codegen_type_size(c, from)),
                   codegen_type_is_signed(c, from));
    }
    if (codegen_type_is_signed(c, from))
        shift_imm(e, A64_OP_ASRV, 1, fill, fill, 63);
    else
        a64_record_emit_move_immediate(e, 1, fill, 0);
    for (unsigned i = 0; i < count; i++) {
        if (i >= source)
            a64_record_emit_move(e, 1, value, fill);
        else if (src)
            a64_record_emit_memory(e, A64_OP_LD, 3, 0, value, v.register_number,
                                   8 * i);
        else {
            int selected_2;
            if (i) {
                selected_2 = static_cast<int>(v.register_high);
            } else {
                selected_2 = static_cast<int>(v.register_number);
            }
            a64_record_emit_move(e, 1, value, selected_2);
            if (!i && codegen_type_size(c, from) < 8)
                extend(e, value, value,
                       static_cast<int>(codegen_type_size(c, from)),
                       codegen_type_is_signed(c, from));
        }
        if (i + 1 == count)
            a64_bignorm(e, to, value);
        a64_record_emit_memory(e, A64_OP_ST, 3, 0, value, A64_REGISTER_FRAME,
                               sl + 8 * i);
    }
    tfree(e, value);
    tfree(e, fill);
    val_free(e, &v);
    return a64_bigslot(e, sl);
}

VPRIV codegen_value a64_bigbool(codegen_context *e, codegen_value v,
                                cc::ast_qualified_type t)
{
    int p = toreg(e, &v), r = treg(e), limb = treg(e);
    a64_record_emit_move_immediate(e, 1, r, 0);
    for (uint64_t i = 0; i < codegen_type_size(e->compile_context, t); i += 8) {
        a64_record_emit_memory(e, A64_OP_LD, 3, 0, limb, p,
                               static_cast<int64_t>(i));
        a64_record_emit_three_registers(e, A64_OP_ORR, 1, r, r, limb);
    }
    a64_record_emit_three_registers(e, A64_OP_SUBS, 1, ZR, r, ZR);
    a64_record_emit_condition_set(e, r, A64_CONDITION_NE);
    tfree(e, limb);
    val_free(e, &v);
    return codegen_value_register(r);
}

VPRIV codegen_value a64_bigcmp(codegen_context *e, int op,
                               cc::ast_qualified_type t, codegen_value a,
                               codegen_value b)
{
    if (a.kind == CODEGEN_VALUE_CONSTANT)
        a = a64_bigconst(e, t, nullptr, a.integer);
    if (b.kind == CODEGEN_VALUE_CONSTANT)
        b = a64_bigconst(e, t, nullptr, b.integer);
    int pa = toreg(e, &a), pb = toreg(e, &b), left = treg(e), right = treg(e),
        result = treg(e);
    unsigned count =
        static_cast<unsigned>(codegen_type_size(e->compile_context, t) / 8);
    uint32_t done = a64_label_new(e);
    for (unsigned i = count; i-- > 0;) {
        a64_record_emit_memory(e, A64_OP_LD, 3, 0, left, pa, 8 * i);
        a64_record_emit_memory(e, A64_OP_LD, 3, 0, right, pb, 8 * i);
        a64_record_emit_three_registers(e, A64_OP_SUBS, 1, ZR, left, right);
        a64_record_emit_condition_set(
            e, result,
            cmp_cond(op, i + 1 == count &&
                             codegen_type_is_signed(e->compile_context, t)));
        if (i)
            a64_branch_condition_emit(e, A64_CONDITION_NE, done);
    }
    deflabel(e, done);
    tfree(e, left);
    tfree(e, right);
    val_free(e, &a);
    val_free(e, &b);
    return codegen_value_register(result);
}

/* Read a limb at a runtime index. Out-of-range limbs are zero, or the
	* sign extension for an arithmetic right shift. Unsigned bounds also catch
	* negative indices, without ever forming an out-of-bounds address. */
static void a64_bigword(codegen_context *e, int rd, int ptr, unsigned n,
                        int index, bool sign)
{
    uint32_t done = a64_label_new(e);
    if (sign) {
        a64_record_emit_memory(e, A64_OP_LD, 3, 0, rd, ptr, 8 * (n - 1));
        shift_imm(e, A64_OP_ASRV, 1, rd, rd, 63);
    } else
        a64_record_emit_move_immediate(e, 1, rd, 0);
    a64_record_emit_immediate(e, A64_OP_SUBSI, 1, ZR, index, n);
    a64_branch_condition_emit(e, A64_CONDITION_HS, done);
    int addr = treg(e);
    shift_imm(e, lex::LEX_TOKEN_LESS_LESS, 1, addr, index, 3);
    a64_record_emit_three_registers(e, A64_OP_ADD, 1, addr, ptr, addr);
    a64_record_emit_memory(e, A64_OP_LD, 3, 0, rd, addr, 0);
    tfree(e, addr);
    deflabel(e, done);
}

static codegen_value a64_bigshift(codegen_context *e, int op,
                                  cc::ast_qualified_type t, codegen_value a,
                                  codegen_value b)
{
    unsigned n =
        static_cast<unsigned>(codegen_type_size(e->compile_context, t)) / 8;
    bool right = op == lex::LEX_TOKEN_GREATER_GREATER,
         sign = right && codegen_type_is_signed(e->compile_context, t);
    int64_t sl = a64_frame_slot_allocate(e, n * 8, 8);
    int pa = toreg(e, &a), count = toreg(e, &b);
    int whole = treg(e), bits = treg(e), complement = treg(e);
    shift_imm(e, A64_OP_LSRV, 1, whole, count, 6);
    a64_record_emit_bitfield(e, A64_OP_UBFM, 1, bits, count, 0, 5);
    a64_record_emit_move_immediate(e, 1, complement, 64);
    a64_record_emit_three_registers(e, A64_OP_SUB, 1, complement, complement,
                                    bits);
    int index = treg(e), value = treg(e), adjacent = treg(e);
    for (unsigned i = 0; i < n; i++) {
        uint32_t done = a64_label_new(e);
        a64_record_emit_move_immediate(e, 1, index, i);
        int selected;
        if (right) {
            selected = A64_OP_ADD;
        } else {
            selected = A64_OP_SUB;
        }
        a64_record_emit_three_registers(e, selected, 1, index, index, whole);
        a64_bigword(e, value, pa, n, index, sign);
        int selected_2;
        if (right) {
            selected_2 = A64_OP_LSRV;
        } else {
            selected_2 = A64_OP_LSLV;
        }
        a64_record_emit_three_registers(e, selected_2, 1, value, value, bits);
        a64_record_emit_three_registers(e, A64_OP_SUBS, 1, ZR, bits, ZR);
        a64_branch_condition_emit(e, A64_CONDITION_EQ, done);
        int selected_3;
        if (right) {
            selected_3 = A64_OP_ADDI;
        } else {
            selected_3 = A64_OP_SUBI;
        }
        a64_record_emit_immediate(e, selected_3, 1, index, index, 1);
        a64_bigword(e, adjacent, pa, n, index, sign);
        int selected_4;
        if (right) {
            selected_4 = A64_OP_LSLV;
        } else {
            selected_4 = A64_OP_LSRV;
        }
        a64_record_emit_three_registers(e, selected_4, 1, adjacent, adjacent,
                                        complement);
        a64_record_emit_three_registers(e, A64_OP_ORR, 1, value, value,
                                        adjacent);
        deflabel(e, done);
        if (i + 1 == n)
            a64_bignorm(e, t, value);
        a64_record_emit_memory(e, A64_OP_ST, 3, 0, value, A64_REGISTER_FRAME,
                               sl + 8 * i);
    }
    tfree(e, whole);
    tfree(e, bits);
    tfree(e, complement);
    tfree(e, index);
    tfree(e, value);
    tfree(e, adjacent);
    val_free(e, &a);
    val_free(e, &b);
    return a64_bigslot(e, sl);
}

/* Negate a private limb object when sign is nonzero. Loads and stores do
	* not alter NZCV, so subtraction borrow travels across every limb. */
static void a64_bigneg_if(codegen_context *e, int ptr, unsigned n, int sign)
{
    uint32_t done = a64_label_new(e);
    a64_record_emit_three_registers(e, A64_OP_SUBS, 1, ZR, sign, ZR);
    a64_branch_condition_emit(e, A64_CONDITION_EQ, done);
    int r = treg(e);
    for (unsigned i = 0; i < n; i++) {
        a64_record_emit_memory(e, A64_OP_LD, 3, 0, r, ptr, 8 * i);
        int selected;
        if (i) {
            selected = A64_OP_SBCS;
        } else {
            selected = A64_OP_SUBS;
        }
        a64_record_emit_three_registers(e, selected, 1, r, ZR, r);
        a64_record_emit_memory(e, A64_OP_ST, 3, 0, r, ptr, 8 * i);
    }
    tfree(e, r);
    deflabel(e, done);
}

/* Restoring unsigned division of magnitudes. The extra remainder limb
	* retains the carry when the divisor occupies the full storage precision. */
static codegen_value a64_bigdiv(codegen_context *e, int op,
                                cc::ast_qualified_type t, codegen_value a,
                                codegen_value b)
{
    unsigned n =
        static_cast<unsigned>(codegen_type_size(e->compile_context, t)) / 8;
    a = a64_bigcopy(e, a, t);
    b = a64_bigcopy(e, b, t);
    int q = toreg(e, &a), d = toreg(e, &b);
    int64_t sl = a64_frame_slot_allocate(e, 8 * (n + 1), 8);
    codegen_value remval = a64_bigslot(e, sl);
    int rem = remval.register_number;
    for (unsigned i = 0; i <= n; i++)
        a64_record_emit_memory(e, A64_OP_ST, 3, 0, ZR, rem, 8 * i);
    int sa = treg(e), sb = treg(e);
    if (codegen_type_is_signed(e->compile_context, t)) {
        a64_record_emit_memory(e, A64_OP_LD, 3, 0, sa, q, 8 * (n - 1));
        a64_record_emit_memory(e, A64_OP_LD, 3, 0, sb, d, 8 * (n - 1));
        shift_imm(e, A64_OP_ASRV, 1, sa, sa, 63);
        shift_imm(e, A64_OP_ASRV, 1, sb, sb, 63);
        a64_bigneg_if(e, q, n, sa);
        a64_bigneg_if(e, d, n, sb);
    }
    int r = treg(e), divisor = treg(e), count = treg(e);
    uint32_t loop = a64_label_new(e), less = a64_label_new(e);
    a64_record_emit_move_immediate(e, 1, count, 64 * n);
    deflabel(e, loop);
    for (unsigned i = 0; i < n; i++) {
        a64_record_emit_memory(e, A64_OP_LD, 3, 0, r, q, 8 * i);
        int selected;
        if (i) {
            selected = A64_OP_ADCS;
        } else {
            selected = A64_OP_ADDS;
        }
        a64_record_emit_three_registers(e, selected, 1, r, r, r);
        a64_record_emit_memory(e, A64_OP_ST, 3, 0, r, q, 8 * i);
    }
    for (unsigned i = 0; i <= n; i++) {
        a64_record_emit_memory(e, A64_OP_LD, 3, 0, r, rem, 8 * i);
        a64_record_emit_three_registers(e, A64_OP_ADCS, 1, r, r, r);
        a64_record_emit_memory(e, A64_OP_ST, 3, 0, r, rem, 8 * i);
    }
    /* Compare with a borrow chain, then subtract only if rem >= d. */
    for (unsigned pass = 0; pass < 2; pass++) {
        for (unsigned i = 0; i <= n; i++) {
            a64_record_emit_memory(e, A64_OP_LD, 3, 0, r, rem, 8 * i);
            if (i < n)
                a64_record_emit_memory(e, A64_OP_LD, 3, 0, divisor, d, 8 * i);
            else
                a64_record_emit_move_immediate(e, 1, divisor, 0);
            int selected_2;
            if (i) {
                selected_2 = A64_OP_SBCS;
            } else {
                selected_2 = A64_OP_SUBS;
            }
            a64_record_emit_three_registers(e, selected_2, 1, r, r, divisor);
            if (pass)
                a64_record_emit_memory(e, A64_OP_ST, 3, 0, r, rem, 8 * i);
        }
        if (!pass)
            a64_branch_condition_emit(e, A64_CONDITION_LO, less);
    }
    a64_record_emit_memory(e, A64_OP_LD, 3, 0, r, q, 0);
    a64_record_emit_immediate(e, A64_OP_ADDI, 1, r, r,
                              1); /* quotient low bit is zero after shift */
    a64_record_emit_memory(e, A64_OP_ST, 3, 0, r, q, 0);
    deflabel(e, less);
    a64_record_emit_immediate(e, A64_OP_SUBSI, 1, count, count, 1);
    a64_branch_condition_emit(e, A64_CONDITION_NE, loop);
    int result;
    if (op == lex::LEX_TOKEN_SLASH) {
        result = q;
    } else {
        result = rem;
    }
    if (codegen_type_is_signed(e->compile_context, t)) {
        if (op == lex::LEX_TOKEN_SLASH)
            a64_record_emit_three_registers(e, A64_OP_EOR, 1, sa, sa, sb);
        a64_bigneg_if(e, result, n, sa);
    }
    a64_record_emit_memory(e, A64_OP_LD, 3, 0, r, result, 8 * (n - 1));
    a64_bignorm(e, t, r);
    a64_record_emit_memory(e, A64_OP_ST, 3, 0, r, result, 8 * (n - 1));
    int selected_3;
    if (op == lex::LEX_TOKEN_SLASH) {
        selected_3 = rem;
    } else {
        selected_3 = q;
    }
    tfree(e, selected_3);
    tfree(e, d);
    tfree(e, r);
    tfree(e, divisor);
    tfree(e, count);
    tfree(e, sa);
    tfree(e, sb);
    return codegen_value_register(result);
}

VPRIV codegen_value a64_bigbin(codegen_context *e, int op,
                               cc::ast_qualified_type t, codegen_value a,
                               codegen_value b)
{
    if (a.kind == CODEGEN_VALUE_CONSTANT)
        a = a64_bigconst(e, t, nullptr, a.integer);
    if (op == lex::LEX_TOKEN_LESS_LESS || op == lex::LEX_TOKEN_GREATER_GREATER)
        return a64_bigshift(e, op, t, a, b);
    if (b.kind == CODEGEN_VALUE_CONSTANT)
        b = a64_bigconst(e, t, nullptr, b.integer);
    if (op == lex::LEX_TOKEN_SLASH || op == lex::LEX_TOKEN_PERCENT)
        return a64_bigdiv(e, op, t, a, b);
    unsigned count =
        static_cast<unsigned>(codegen_type_size(e->compile_context, t) / 8);
    int64_t sl = a64_frame_slot_allocate(e, count * 8, 8);
    int pa = toreg(e, &a), pb = toreg(e, &b), left = treg(e), right = treg(e);
    if (op == lex::LEX_TOKEN_STAR) {
        /* Base 2^32 schoolbook multiplication: product + destination + carry
			* fits exactly in 64 bits. Discard terms above the result precision. */
        int carry = treg(e), acc = treg(e);
        for (unsigned i = 0; i < count; i++)
            a64_record_emit_memory(e, A64_OP_ST, 3, 0, ZR, A64_REGISTER_FRAME,
                                   sl + 8 * i);
        for (unsigned i = 0; i < 2 * count; i++) {
            a64_record_emit_move_immediate(e, 1, carry, 0);
            a64_record_emit_memory(e, A64_OP_LD, 2, 0, left, pa, 4 * i);
            for (unsigned j = 0; j < 2 * count - i; j++) {
                a64_record_emit_memory(e, A64_OP_LD, 2, 0, right, pb, 4 * j);
                a64_record_emit_memory(e, A64_OP_LD, 2, 0, acc,
                                       A64_REGISTER_FRAME, sl + 4 * (i + j));
                a64_record_emit_four_registers(e, A64_OP_MADD, 1, right, left,
                                               right, acc);
                a64_record_emit_three_registers(e, A64_OP_ADD, 1, right, right,
                                                carry);
                a64_record_emit_memory(e, A64_OP_ST, 2, 0, right,
                                       A64_REGISTER_FRAME, sl + 4 * (i + j));
                shift_imm(e, A64_OP_LSRV, 1, carry, right, 32);
            }
        }
        tfree(e, carry);
        tfree(e, acc);
        a64_record_emit_memory(e, A64_OP_LD, 3, 0, left, A64_REGISTER_FRAME,
                               sl + 8 * (count - 1));
        a64_bignorm(e, t, left);
        a64_record_emit_memory(e, A64_OP_ST, 3, 0, left, A64_REGISTER_FRAME,
                               sl + 8 * (count - 1));
    } else
        for (unsigned i = 0; i < count; i++) {
            a64_record_emit_memory(e, A64_OP_LD, 3, 0, left, pa, 8 * i);
            a64_record_emit_memory(e, A64_OP_LD, 3, 0, right, pb, 8 * i);
            int insn;
            if (op == lex::LEX_TOKEN_PLUS) {
                if (i) {
                    insn = A64_OP_ADCS;
                } else {
                    insn = A64_OP_ADDS;
                }
            } else if (op == lex::LEX_TOKEN_MINUS) {
                if (i) {
                    insn = A64_OP_SBCS;
                } else {
                    insn = A64_OP_SUBS;
                }
            } else if (op == lex::LEX_TOKEN_AMPERSAND) {
                insn = A64_OP_AND;
            } else if (op == lex::LEX_TOKEN_PIPE) {
                insn = A64_OP_ORR;
            } else if (op == lex::LEX_TOKEN_CARET) {
                insn = A64_OP_EOR;
            } else {
                insn = 0;
            }
            if (!insn)
                codegen_fatal_report(e, 0,
                                     "arbitrary-width ARM integer operator is "
                                     "not supported yet");
            a64_record_emit_three_registers(e, insn, 1, left, left, right);
            if (i + 1 == count)
                a64_bignorm(e, t, left);
            a64_record_emit_memory(e, A64_OP_ST, 3, 0, left, A64_REGISTER_FRAME,
                                   sl + 8 * i);
        }
    tfree(e, left);
    tfree(e, right);
    val_free(e, &a);
    val_free(e, &b);
    return a64_bigslot(e, sl);
}

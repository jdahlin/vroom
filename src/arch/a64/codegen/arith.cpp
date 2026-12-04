/* vcc code generator: integer helpers, truth tests, casts, arithmetic */
#include <bit>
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

/* ---------------- truth tests ---------------- */

/* ---------------- casts ---------------- */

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
                          std::countr_zero(static_cast<uint64_t>(m)));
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

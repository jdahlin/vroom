/* vcc code generator: integer helpers, truth tests, casts, arithmetic */
#include <bit>
#include "common/literal.h"
#include "../../../codegen/codegen-internal.h"
namespace codegen
{

/* ---------------- integer helpers ---------------- */

/* extend the low `from` bytes of r to 64 bits */
VPRIV void extend(CodegenContext *e, int rd, int rs, int from, bool sgn)
{
    switch (from) {
    case 1: {
        int selected = 0;
        if (sgn) {
            selected = A64OpSbfm;
        } else {
            selected = A64OpUbfm;
        }
        a64_record_emit_bitfield(e, selected, 1, rd, rs, 0, 7);
    } break;
    case 2: {
        int selected_2 = 0;
        if (sgn) {
            selected_2 = A64OpSbfm;
        } else {
            selected_2 = A64OpUbfm;
        }
        a64_record_emit_bitfield(e, selected_2, 1, rd, rs, 0, 15);
    } break;
    case 4:
        if (sgn)
            a64_record_emit_bitfield(e, A64OpSbfm, 1, rd, rs, 0, 31);
        else
            a64_record_emit_three_registers(e, A64OpMov, 0, rd, rs, 0);
        break;
    default:
        a64_record_emit_move(e, 1, rd, rs);
    }
}

/* ---------------- truth tests ---------------- */

/* ---------------- casts ---------------- */

/* ---------------- arithmetic ---------------- */

VPRIV void shift_imm(CodegenContext *e, int op, int x, int rd, int rn, int k)
{
    int w = 0;
    if (x) {
        w = 64;
    } else {
        w = 32;
    }

    k &= w - 1;
    if (op == lex::LexTokenLessLess)
        a64_record_emit_bitfield(e, A64OpUbfm, x, rd, rn, (w - k) % w,
                                 w - 1 - k);
    else if (op == A64OpAsrv)
        a64_record_emit_bitfield(e, A64OpSbfm, x, rd, rn, k, w - 1);
    else
        a64_record_emit_bitfield(e, A64OpUbfm, x, rd, rn, k, w - 1);
}

VPRIV CodegenValue arith(CodegenContext *e, int op, cc::AstQualifiedType ty,
                         CodegenValue a, CodegenValue b)
{
    cc::Context *c = e->compile_context;
    int x = X(c, ty), ra = 0, rb = 0;
    bool sg = codegen_type_is_signed(c, ty);

    /* commutative: constant on the right */
    if (a.kind == CodegenValueConstant && b.kind != CodegenValueConstant &&
        (op == lex::LexTokenPlus || op == lex::LexTokenStar ||
         op == lex::LexTokenAmpersand || op == lex::LexTokenPipe ||
         op == lex::LexTokenCaret)) {
        CodegenValue t = a;

        a = b;
        b = t;
    }
    if (b.kind == CodegenValueConstant) {
        int id = em_bin_identity(c, ty, op, b.integer);

        if (id == EmIdLeft) {
            if (a.kind == CodegenValueConstant)
                return codegen_value_constant(
                    codegen_integer_truncate(c, a.integer, ty));
            /* A 32-bit operation clears high bits even after a lazy narrowing cast. */
            if (!x) {
                ra = toreg(e, &a);
                extend(e, ra, ra, 4, false);
            }
            return a;
        }
        if (id == EmIdZero || id == EmIdOnes) {
            val_free(e, &a);
            return codegen_value_constant(
                id == EmIdZero ? 0 : codegen_integer_truncate(c, -1, ty));
        }
        if (e->unit->options->opt && !e->unit->cleanups_disabled &&
            em_xor_not(c, ty, op, b.integer)) {
            ra = toreg(e, &a);
            a64_record_emit_three_registers(e, A64OpOrn, x, ra, Zr, ra);
            return a;
        }

        if (e->unit->options->opt && !e->unit->cleanups_disabled &&
            (op == lex::LexTokenSlash || op == lex::LexTokenPercent)) {
            EmUdivconstRecipe recipe;
            EmSdivconstRecipe signed_recipe;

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
            EmSdivpow2Recipe recipe;

            if (em_sdivpow2(c, ty, op, b.integer, &recipe))
                return a64_sdivpow2(e, a, &recipe);
        }
        em_divpow2(c, ty, &op, &b.integer);
    }
    ra = toreg(e, &a);
    if (b.kind == CodegenValueConstant) {
        auto k = static_cast<int64_t>(b.integer);
        uint64_t m = 0;
        if (x) {
            m = static_cast<uint64_t>(k);
        } else {
            m = static_cast<uint32_t>(k);
        }

        switch (op) {
        case lex::LexTokenPlus: {
            int64_t selected = 0;
            if (x) {
                selected = k;
            } else {
                selected = static_cast<int32_t>(k);
            }
            a64_record_emit_immediate(e, A64OpAddi, x, ra, ra, selected);
        }
            return a;
        case lex::LexTokenMinus: {
            int64_t selected_2 = 0;
            if (x) {
                selected_2 = k;
            } else {
                selected_2 = static_cast<int32_t>(k);
            }
            a64_record_emit_immediate(e, A64OpSubi, x, ra, ra, selected_2);
        }
            return a;
        case lex::LexTokenStar:
            if (a64_mulconst(e, ty, ra, b.integer))
                return a;
            if (std::has_single_bit(m)) {
                shift_imm(e, lex::LexTokenLessLess, x, ra, ra,
                          std::countr_zero(m));
                return a;
            }
            break;
        case lex::LexTokenAmpersand:
        case lex::LexTokenPipe:
        case lex::LexTokenCaret:
            if (a64_logical_immediate_is_encodable(m, x)) {
                int selected_3 = 0;
                if (op == lex::LexTokenAmpersand) {
                    selected_3 = A64OpAndi;
                } else if (op == lex::LexTokenPipe) {
                    selected_3 = A64OpOrri;
                } else {
                    selected_3 = A64OpEori;
                }
                a64_record_emit_immediate(e, selected_3, x, ra, ra,
                                          static_cast<int64_t>(m));
                return a;
            }
            if (op == lex::LexTokenAmpersand && m == 0) {
                a64_record_emit_move_immediate(e, x, ra, 0);
                return a;
            }
            if ((op == lex::LexTokenPipe || op == lex::LexTokenCaret) && m == 0)
                return a;
            break;
        case lex::LexTokenLessLess:
            shift_imm(e, lex::LexTokenLessLess, x, ra, ra, static_cast<int>(k));
            return a;
        case lex::LexTokenGreaterGreater: {
            int selected_4 = 0;
            if (sg) {
                selected_4 = A64OpAsrv;
            } else {
                selected_4 = A64OpLsrv;
            }
            shift_imm(e, selected_4, x, ra, ra, static_cast<int>(k));
        }
            return a;
        }
    }
    rb = toreg(e, &b);
    switch (op) {
    case lex::LexTokenPlus:
        a64_record_emit_three_registers(e, A64OpAdd, x, ra, ra, rb);
        break;
    case lex::LexTokenMinus:
        a64_record_emit_three_registers(e, A64OpSub, x, ra, ra, rb);
        break;
    case lex::LexTokenStar:
        a64_record_emit_four_registers(e, A64OpMadd, x, ra, ra, rb, Zr);
        break;
    case lex::LexTokenSlash: {
        int selected_5 = 0;
        if (sg) {
            selected_5 = A64OpSdiv;
        } else {
            selected_5 = A64OpUdiv;
        }
        a64_record_emit_three_registers(e, selected_5, x, ra, ra, rb);
    } break;
    case lex::LexTokenPercent: {
        int selected_6 = 0;
        if (sg) {
            selected_6 = A64OpSdiv;
        } else {
            selected_6 = A64OpUdiv;
        }
        a64_record_emit_three_registers(e, selected_6, x, RX16, ra, rb);
    }
        a64_record_emit_four_registers(e, A64OpMsub, x, ra, RX16, rb, ra);
        break;
    case lex::LexTokenAmpersand:
        a64_record_emit_three_registers(e, A64OpAnd, x, ra, ra, rb);
        break;
    case lex::LexTokenPipe:
        a64_record_emit_three_registers(e, A64OpOrr, x, ra, ra, rb);
        break;
    case lex::LexTokenCaret:
        a64_record_emit_three_registers(e, A64OpEor, x, ra, ra, rb);
        break;
    case lex::LexTokenLessLess:
        a64_record_emit_three_registers(e, A64OpLslv, x, ra, ra, rb);
        break;
    case lex::LexTokenGreaterGreater: {
        int selected_7 = 0;
        if (sg) {
            selected_7 = A64OpAsrv;
        } else {
            selected_7 = A64OpLsrv;
        }
        a64_record_emit_three_registers(e, selected_7, x, ra, ra, rb);
    } break;
    default:
        codegen_fatal_report(e, 0, "unsupported operator %d", op);
    }
    tfree(e, rb);
    return a;
}
} // namespace codegen

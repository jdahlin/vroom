/*
 * identity.c: integer identities with a constant right-hand side (x + 0, x * 1, x & 0, x | -1 ...),
 * shared by every target.
 *
 * em_bin_identity(c, ty, op, rhs) names what the operation does (EM_ID_LEFT: the left operand, _ZERO,
 * _ONES, _NONE).  It is a recipe only: the caller keeps the effects of the operands and converts the
 * kept value to ty.  The constant is first wrapped to the type (codegen_integer_truncate), so `x & 0xffffffff` on
 * a 32-bit type is the identity.  Shift counts are judged by value 0 only, since their type is not
 * the left operand's.
 */
#include "../codegen-internal.h"

/* A recipe only: callers retain effects and normalize the retained value to ty. */
VPRIV int em_bin_identity(cc::Context *c, cc::AstQualifiedType ty, int op,
                          I128 rhs)
{
    if (!codegen_type_is_integer(c, ty) || codegen_type_is_bitint(c, ty) ||
        !codegen_type_size(c, ty) || codegen_type_size(c, ty) > 8)
        return EmIdNone;
    /* Shift counts have their own promoted type, not the left operand's type. */
    if (op == lex::LexTokenLessLess || op == lex::LexTokenGreaterGreater) {
        if (rhs == 0) {
            return EmIdLeft;
        } else {
            return EmIdNone;
        }
    }
    rhs = codegen_integer_truncate(c, rhs, ty);
    switch (op) {
    case lex::LexTokenPlus:
    case lex::LexTokenMinus:
    case lex::LexTokenCaret: {
        if (rhs == 0) {
            return EmIdLeft;
        } else {
            return EmIdNone;
        }
    }
    case lex::LexTokenStar: {
        if (rhs == 0) {
            return EmIdZero;
        } else if (rhs == 1) {
            return EmIdLeft;
        } else {
            return EmIdNone;
        }
    }
    case lex::LexTokenSlash: {
        if (rhs == 1) {
            return EmIdLeft;
        } else {
            return EmIdNone;
        }
    }
    case lex::LexTokenPercent: {
        if (rhs == 1) {
            return EmIdZero;
        } else {
            return EmIdNone;
        }
    }
    case lex::LexTokenAmpersand: {
        if (rhs == 0) {
            return EmIdZero;
        } else if (rhs == codegen_integer_truncate(c, -1, ty)) {
            return EmIdLeft;
        } else {
            return EmIdNone;
        }
    }
    case lex::LexTokenPipe: {
        if (rhs == 0) {
            return EmIdLeft;
        } else if (rhs == codegen_integer_truncate(c, -1, ty)) {
            return EmIdOnes;
        } else {
            return EmIdNone;
        }
    }
    default:
        return EmIdNone;
    }
}

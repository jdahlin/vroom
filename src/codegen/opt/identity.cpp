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
VPRIV int em_bin_identity(cc::Context *c, cc::ast_qualified_type ty, int op,
                          i128 rhs)
{
    if (!codegen_type_is_integer(c, ty) || codegen_type_is_bitint(c, ty) ||
        !codegen_type_size(c, ty) || codegen_type_size(c, ty) > 8)
        return EM_ID_NONE;
    /* Shift counts have their own promoted type, not the left operand's type. */
    if (op == lex::LEX_TOKEN_LESS_LESS || op == lex::LEX_TOKEN_GREATER_GREATER)
        return rhs == 0 ? EM_ID_LEFT : EM_ID_NONE;
    rhs = codegen_integer_truncate(c, rhs, ty);
    switch (op) {
    case lex::LEX_TOKEN_PLUS:
    case lex::LEX_TOKEN_MINUS:
    case lex::LEX_TOKEN_CARET:
        return rhs == 0 ? EM_ID_LEFT : EM_ID_NONE;
    case lex::LEX_TOKEN_STAR:
        return rhs == 0 ? EM_ID_ZERO : rhs == 1 ? EM_ID_LEFT : EM_ID_NONE;
    case lex::LEX_TOKEN_SLASH:
        return rhs == 1 ? EM_ID_LEFT : EM_ID_NONE;
    case lex::LEX_TOKEN_PERCENT:
        return rhs == 1 ? EM_ID_ZERO : EM_ID_NONE;
    case lex::LEX_TOKEN_AMPERSAND:
        return rhs == 0                                     ? EM_ID_ZERO
               : rhs == codegen_integer_truncate(c, -1, ty) ? EM_ID_LEFT
                                                            : EM_ID_NONE;
    case lex::LEX_TOKEN_PIPE:
        return rhs == 0                                     ? EM_ID_LEFT
               : rhs == codegen_integer_truncate(c, -1, ty) ? EM_ID_ONES
                                                            : EM_ID_NONE;
    default:
        return EM_ID_NONE;
    }
}

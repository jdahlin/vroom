/* C's binary operator tokens as the operations of constant folding
   (common/constant-arithmetic.h), for the evaluator and the lowering. */
#ifndef VCC_FRONTEND_C_CONSTANT_OPERATIONS_H
#define VCC_FRONTEND_C_CONSTANT_OPERATIONS_H

#include "common/constant-arithmetic.h"
#include "frontend/lex/lex.h"

namespace cc
{

/* false: the token is not an integer operator with a value of its own */
inline bool integer_operation_of(int token, common::IntegerOperation *operation)
{
    switch (token) {
    case lex::LexTokenPlus:
        *operation = common::IntegerOperation::Add;
        return true;
    case lex::LexTokenMinus:
        *operation = common::IntegerOperation::Subtract;
        return true;
    case lex::LexTokenStar:
        *operation = common::IntegerOperation::Multiply;
        return true;
    case lex::LexTokenSlash:
        *operation = common::IntegerOperation::Divide;
        return true;
    case lex::LexTokenPercent:
        *operation = common::IntegerOperation::Remainder;
        return true;
    case lex::LexTokenAmpersand:
        *operation = common::IntegerOperation::And;
        return true;
    case lex::LexTokenPipe:
        *operation = common::IntegerOperation::Or;
        return true;
    case lex::LexTokenCaret:
        *operation = common::IntegerOperation::Xor;
        return true;
    case lex::LexTokenLessLess:
        *operation = common::IntegerOperation::ShiftLeft;
        return true;
    case lex::LexTokenGreaterGreater:
        *operation = common::IntegerOperation::ShiftRight;
        return true;
    default:
        return false;
    }
}

inline bool float_operation_of(int token, common::FloatOperation *operation)
{
    switch (token) {
    case lex::LexTokenPlus:
        *operation = common::FloatOperation::Add;
        return true;
    case lex::LexTokenMinus:
        *operation = common::FloatOperation::Subtract;
        return true;
    case lex::LexTokenStar:
        *operation = common::FloatOperation::Multiply;
        return true;
    case lex::LexTokenSlash:
        *operation = common::FloatOperation::Divide;
        return true;
    default:
        return false;
    }
}

inline bool comparison_of(int token, common::Comparison *comparison)
{
    switch (token) {
    case lex::LexTokenLess:
        *comparison = common::Comparison::Less;
        return true;
    case lex::LexTokenLessEqual:
        *comparison = common::Comparison::LessEqual;
        return true;
    case lex::LexTokenGreater:
        *comparison = common::Comparison::Greater;
        return true;
    case lex::LexTokenGreaterEqual:
        *comparison = common::Comparison::GreaterEqual;
        return true;
    case lex::LexTokenEqualEqual:
        *comparison = common::Comparison::Equal;
        return true;
    case lex::LexTokenExclamationEqual:
        *comparison = common::Comparison::NotEqual;
        return true;
    default:
        return false;
    }
}

} // namespace cc
#endif

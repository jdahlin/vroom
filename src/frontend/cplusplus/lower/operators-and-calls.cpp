/* operators-and-calls.cpp: operators, assignments, calls and conditionals (lower-internal.h) */
#include <array>
#include "lower-internal.h"
#include "frontend/cplusplus/builtin-registry.h"
#include <math.h>

namespace cplusplus::lowering
{

/* the C token of an operator */
int c_operator(PreprocessingOpOrPunc op)
{
    switch (preprocessing_op_or_punc_primary(op)) {
    case PreprocessingOpOrPunc::Plus:
        return lex::LexTokenPlus;
    case PreprocessingOpOrPunc::Minus:
        return lex::LexTokenMinus;
    case PreprocessingOpOrPunc::Star:
        return lex::LexTokenStar;
    case PreprocessingOpOrPunc::Slash:
        return lex::LexTokenSlash;
    case PreprocessingOpOrPunc::Percent:
        return lex::LexTokenPercent;
    case PreprocessingOpOrPunc::Caret:
        return lex::LexTokenCaret;
    case PreprocessingOpOrPunc::Ampersand:
        return lex::LexTokenAmpersand;
    case PreprocessingOpOrPunc::Bar:
        return lex::LexTokenPipe;
    case PreprocessingOpOrPunc::LessLess:
        return lex::LexTokenLessLess;
    case PreprocessingOpOrPunc::GreaterGreater:
        return lex::LexTokenGreaterGreater;
    case PreprocessingOpOrPunc::EqualEqual:
        return lex::LexTokenEqualEqual;
    case PreprocessingOpOrPunc::ExclamationEqual:
        return lex::LexTokenExclamationEqual;
    case PreprocessingOpOrPunc::Less:
        return lex::LexTokenLess;
    case PreprocessingOpOrPunc::Greater:
        return lex::LexTokenGreater;
    case PreprocessingOpOrPunc::LessEqual:
        return lex::LexTokenLessEqual;
    case PreprocessingOpOrPunc::GreaterEqual:
        return lex::LexTokenGreaterEqual;
    case PreprocessingOpOrPunc::Tilde:
        return lex::LexTokenTilde;
    case PreprocessingOpOrPunc::Exclamation:
        return lex::LexTokenExclamation;
    /* a compound assignment's operator is the binary one */
    case PreprocessingOpOrPunc::PlusEqual:
        return lex::LexTokenPlus;
    case PreprocessingOpOrPunc::MinusEqual:
        return lex::LexTokenMinus;
    case PreprocessingOpOrPunc::StarEqual:
        return lex::LexTokenStar;
    case PreprocessingOpOrPunc::SlashEqual:
        return lex::LexTokenSlash;
    case PreprocessingOpOrPunc::PercentEqual:
        return lex::LexTokenPercent;
    case PreprocessingOpOrPunc::CaretEqual:
        return lex::LexTokenCaret;
    case PreprocessingOpOrPunc::AmpersandEqual:
        return lex::LexTokenAmpersand;
    case PreprocessingOpOrPunc::BarEqual:
        return lex::LexTokenPipe;
    case PreprocessingOpOrPunc::LessLessEqual:
        return lex::LexTokenLessLess;
    case PreprocessingOpOrPunc::GreaterGreaterEqual:
        return lex::LexTokenGreaterGreater;
    default:
        return 0;
    }
}

bool is_comparison(int op)
{
    return op == lex::LexTokenEqualEqual ||
           op == lex::LexTokenExclamationEqual || op == lex::LexTokenLess ||
           op == lex::LexTokenGreater || op == lex::LexTokenLessEqual ||
           op == lex::LexTokenGreaterEqual;
}

} // namespace cplusplus::lowering

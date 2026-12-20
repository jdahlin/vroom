/*
 * literal.cpp: [expr.prim.literal] Literals, [lex.icon] Integer literals.
 */
#include "expressions.h"

namespace cplusplus::sema2
{

/* [expr.prim.literal]/1: "A literal is a primary expression.  The type of a
   literal is determined based on its form as specified in [lex.literal].
   A string-literal is an lvalue, a user-defined-literal has the same value
   category as the corresponding operator call expression, and any other
   literal is a prvalue." */
Analysed<Expression> ExpressionRules::literal(SyntaxElement token)
{
    switch (context.literal_kind(token)) {
    case LiteralKind::IntegerLiteral:
        return integer_literal(token);
    case LiteralKind::CharacterLiteral:
        return context.not_yet(token, "lex.ccon", "a character-literal");
    case LiteralKind::FloatingPointLiteral:
        return context.not_yet(token, "lex.fcon", "a floating-point-literal");
    case LiteralKind::StringLiteral:
        return context.not_yet(token, "lex.string", "a string-literal");
    case LiteralKind::BooleanLiteral:
        return context.not_yet(token, "lex.bool", "a boolean-literal");
    case LiteralKind::PointerLiteral:
        return context.not_yet(token, "lex.nullptr", "a pointer-literal");
    case LiteralKind::UserDefinedLiteral:
        return context.not_yet(token, "lex.ext", "a user-defined-literal");
    case LiteralKind::None:
        break;
    }
    return context.not_yet(token, "expr.prim", "this token");
}

/* [lex.icon]/3: "The type of an integer-literal is the first type in the
   list in Table 8 corresponding to its optional integer-suffix in which its
   value can be represented."  The lexer has chosen the type and computed
   the value ([lex.icon]/1); a prvalue of that type and value */
Analysed<Expression> ExpressionRules::integer_literal(SyntaxElement token)
{
    Type type = context.integer_literal_type(token);
    if (!type.is_int())
        return context.not_yet(token, "basic.fundamental",
                               "an integer literal of a type other than int");
    return context.prvalue_literal(context.location(token), type,
                                   context.integer_literal_value(token));
}

} // namespace cplusplus::sema2

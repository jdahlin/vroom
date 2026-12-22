/*
 * literal.cpp: [expr.prim.literal] Literals, [lex.icon] Integer literals,
 * [lex.fcon] Floating-point literals, [lex.string] String literals.
 */
#include "expressions.h"
#include "../../context/expression-nodes.h"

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
        return integral_literal(token, LiteralCategory::Integer);
    case LiteralKind::CharacterLiteral:
        return integral_literal(token, LiteralCategory::Character);
    case LiteralKind::BooleanLiteral:
        return integral_literal(token, LiteralCategory::Boolean);
    case LiteralKind::FloatingPointLiteral:
        return floating_literal(token);
    case LiteralKind::StringLiteral:
        return string_literal(token);
    /* [lex.nullptr]/1: "The pointer-literal is the keyword nullptr.  It is
       a prvalue of type std::nullptr_t" */
    case LiteralKind::PointerLiteral:
        return new (context) LiteralExpression(
            token, Type::fundamental(FundamentalType::StdNullptrT), 0,
            LiteralCategory::Pointer);
    case LiteralKind::UserDefinedLiteral:
        return context.not_yet(token, "lex.ext", "a user-defined-literal");
    case LiteralKind::None:
        break;
    }
    return context.not_yet(token, "expr.prim", "this token");
}

/* [lex.icon]/3: "The type of an integer-literal is the first type in the
   list in Table 8 corresponding to its optional integer-suffix in which its
   value can be represented."  [lex.ccon]: a character-literal's type is
   its encoding prefix's (char, int for a multicharacter one, char8_t,
   char16_t, char32_t, wchar_t); [lex.bool]/1: "The Boolean literals are
   the keywords false and true.  Such literals are prvalues and have type
   bool."  The lexer has chosen the type and computed the value; a
   prvalue of that type and value (a value of the model: sign-extended in
   a signed type) */
Analysed<Expression> ExpressionRules::integral_literal(SyntaxElement token,
                                                       LiteralCategory category)
{
    Type type = context.integer_literal_type(token);
    if (!type.is_integral())
        return context.not_yet(token, "lex.literal", "this literal");
    return new (context) LiteralExpression(
        token, type,
        context.integral_value(context.integer_literal_value(token),
                               type.fundamental_type()),
        category);
}

/* [lex.string]/6, /7, /10, /11: "array of n const char" (char8_t, char16_t,
   char32_t, wchar_t by its encoding-prefix), "where n is the size of the
   string": its code units and, /12, the '\0' appended to them */
Analysed<Expression> ExpressionRules::string_literal(SyntaxElement token)
{
    Type character = Type::fundamental(context.string_literal_type(token));
    if (!character.is_integral())
        return context.not_yet(token, "lex.string", "this string-literal");
    StringUnits units = context.string_literal_units(token);
    return new (context) StringLiteralExpression(
        token,
        context.array_of(character.qualified({.const_ = true}),
                         Optional<uint32_t>(units.count + 1)),
        units);
}

/* [lex.fcon]/1: "The type of a floating-point-literal is determined by its
   floating-point-suffix as specified in Table 10"; the lexer has chosen it
   and computed the value (a long double's is not in the model yet) */
Analysed<Expression> ExpressionRules::floating_literal(SyntaxElement token)
{
    Type type = context.integer_literal_type(token);
    auto value = context.floating_literal_value(token);
    /* (a long double's value is not in the model: the literal has its
       type, and what reads it refuses) */
    if (!value && type.fundamental_type() == FundamentalType::LongDouble)
        return new (context)
            LiteralExpression(token, type, 0, LiteralCategory::Floating);
    if (!value)
        return context.not_yet(token, "lex.fcon",
                               "this floating-point-literal");
    return new (context)
        LiteralExpression(token, type, *value, LiteralCategory::Floating);
}

} // namespace cplusplus::sema2

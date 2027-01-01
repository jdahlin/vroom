/*
 * literal.cpp: [expr.prim.literal] Literals, [lex.icon] Integer literals,
 * [lex.fcon] Floating-point literals, [lex.string] String literals.
 */
module;

#include <algorithm>
#include <bit>
#include <stddef.h>
#include <stdint.h>
#include <string_view>
#include "common/big-integer.h"

module cplusplus;

import :internal;
import :rules_expression;
import :rules_template;
import :context;
import :rules_basic;

extern "C++" {

namespace cplusplus::sema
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
        if (context.literal_suffix_offset(token))
            return imaginary_literal(token, false);
        return integral_literal(token, LiteralCategory::Integer);
    case LiteralKind::CharacterLiteral:
        return integral_literal(token, LiteralCategory::Character);
    case LiteralKind::BooleanLiteral:
        return integral_literal(token, LiteralCategory::Boolean);
    case LiteralKind::FloatingPointLiteral:
        if (context.literal_suffix_offset(token))
            return imaginary_literal(token, true);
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
        return user_defined_literal(token);
    case LiteralKind::None:
        break;
    }
    return context.not_yet(token, "expr.prim", "this token");
}

/* whether `found` has a literal operator of one parameter of `type` */
static bool takes(Context &context, const LookupResult &found, Type type)
{
    for (Declaration d : found) {
        auto function = d.as_function();
        if (!function || function->parameters().size() != 1)
            continue;
        for (Parameter parameter : function->parameters())
            if (context.unqualified(parameter.type) == type)
                return true;
    }
    return false;
}

/* [over.literal]/5: "A numeric literal operator template is a literal operator
   template whose template-parameter-list has a single template-parameter that
   is a non-type template parameter pack" of characters */
static bool is_numeric(Template t)
{
    return t.parameter_count() == 1 && t.parameter(0).pack;
}

/* the literal operator templates of `found` that take numbers; the others may
   take a string literal */
static uint32_t template_count(const LookupResult &found, bool numeric)
{
    uint32_t templates = 0;
    for (Declaration d : found)
        if (auto t = d.as_template(); t && is_numeric(*t) == numeric)
            templates++;
    return templates;
}

/* [lex.icon]: the value of an integer-literal spelled `digits`, without
   separators or suffix; none past 64 bits or of another form */
static Optional<uint64_t> integer_of(std::string_view digits)
{
    unsigned base = 10;
    if (digits.size() > 1 && digits[0] == '0') {
        base = 8;
        size_t prefix = 1;
        if (digits[1] == 'x' || digits[1] == 'X') {
            base = 16;
            prefix = 2;
        } else if (digits[1] == 'b' || digits[1] == 'B') {
            base = 2;
            prefix = 2;
        }
        digits.remove_prefix(prefix);
    }
    uint64_t value = 0;
    for (char c : digits) {
        unsigned digit = base;
        if (c >= '0' && c <= '9')
            digit = static_cast<unsigned>(c - '0');
        else if (c >= 'a' && c <= 'f')
            digit = static_cast<unsigned>(c - 'a') + 10;
        else if (c >= 'A' && c <= 'F')
            digit = static_cast<unsigned>(c - 'A') + 10;
        if (digit >= base || value > (UINT64_MAX - digit) / base)
            return none_value;
        value = value * base + digit;
    }
    return value;
}

/* [over.literal]/6: whether `t` is a string literal operator template, of one
   non-type parameter of class type */
static bool takes_string(Context &context, Template t)
{
    if (t.parameter_count() != 1)
        return false;
    TemplateParameter parameter = t.parameter(0);
    if (parameter.kind != TemplateParameterKind::NonType || parameter.pack)
        return false;
    Type type = context.bound_type(parameter.type);
    return type.has_placeholder() || type.as_class();
}

/* [lex.ext]/5: "If S contains a literal operator template with a non-type
   template parameter for which str is a well-formed template-argument": the
   argument; none for the call operator "" X(str, len) of S's functions */
Analysed<Optional<TemplateArgument>>
ExpressionRules::string_argument(SyntaxElement token, const LookupResult &found,
                                 Expression literal)
{
    Optional<Template> one;
    bool functions = false;
    for (Declaration d : found) {
        auto t = d.as_template();
        if (!t)
            functions = true;
        else if (takes_string(context, *t) && one)
            return context.not_yet(token, "over.literal",
                                   "a choice among string literal operator "
                                   "templates of a suffix");
        else if (takes_string(context, *t))
            one = *t;
    }
    if (!one && functions)
        return Optional<TemplateArgument>(none_value);
    if (!one)
        return context.not_yet(token, "over.literal",
                               "a literal operator template of this form");
    if (functions)
        return context.not_yet(token, "over.literal",
                               "a choice among a string literal operator "
                               "template and functions of a suffix");
    auto argument = TemplateRules(context).non_type_argument(
        context.bound_type(one->parameter(0).type), literal,
        context.location(token));
    if (!argument)
        return argument.failure();
    return Optional<TemplateArgument>(*argument);
}

/* [lex.fcon]: whether the characters of a numeric literal have a period or an
   exponent */
static bool is_floating(std::string_view digits)
{
    std::string_view exponent = "eE.";
    if (digits.size() > 1 && (digits[1] == 'x' || digits[1] == 'X'))
        exponent = "pP.";
    return digits.find_first_of(exponent) != std::string_view::npos;
}

/* [lex.ext]/3 to /6: the type of the first argument the call a
   user-defined-literal is would have, `before` its ud-suffix */
Analysed<Type> ExpressionRules::literal_type(SyntaxElement token,
                                             std::string_view before,
                                             bool of_character)
{
    if (before[0] == '.' || (before[0] >= '0' && before[0] <= '9')) {
        if (is_floating(before))
            return Type::fundamental(FundamentalType::LongDouble);
        return Type::fundamental(FundamentalType::UnsignedLongLongInt);
    }
    if (of_character)
        return context.integer_literal_type(token);
    auto literal = string_literal(token);
    if (!literal)
        return literal.failure();
    return context.pointer_to(literal->type().as_array()->element());
}

/* clang's words for a user-defined-literal no operator takes, `argument` its
   first argument's type */
static Failed no_literal_operator(Context &context, SyntaxElement token,
                                  Name name, bool numeric, Type argument)
{
    if (numeric)
        return context.ill_formed(
            token, "lex.ext",
            "no matching literal operator for call to '{}' with argument of "
            "type '{}' or 'const char *', and no matching literal operator "
            "template",
            name, argument);
    if (argument.as_pointer())
        return context.ill_formed(
            token, "lex.ext",
            "no matching literal operator for call to '{}' with arguments of "
            "types '{}' and '{}', and no matching literal operator template",
            name, argument, Type::fundamental(context.size_type()));
    return context.ill_formed(token, "lex.ext",
                              "no matching literal operator for call to '{}' "
                              "with argument of type '{}'",
                              name, argument);
}

/*
 * [lex.ext]/2: "A user-defined-literal is treated as a call to a literal
 * operator or literal operator template ([over.literal]).  To determine the
 * form of this call for a given user-defined-literal L with ud-suffix X,
 * the literal-operator-id whose literal suffix identifier is X is looked up
 * in the context of L using the rules for unqualified name lookup"
 */
Analysed<Expression> ExpressionRules::user_defined_literal(SyntaxElement token)
{
    OwnedBuffer text;
    size_t length = context.spelling(token, text.get());
    std::string_view spelling(text.data(), length);
    bool numeric =
        spelling[0] == '.' || (spelling[0] >= '0' && spelling[0] <= '9');
    bool of_character =
        !numeric && spelling[spelling.find_last_of("\"'")] == '\'';
    size_t at = context.literal_suffix_offset(token);
    if (of_character)
        at = spelling.find_last_of('\'') + 1;
    OwnedBuffer of_string;
    if (!numeric && !of_character)
        context.string_literal_suffix(token, of_string.get());
    std::string_view suffix(of_string.data(), of_string.size());
    /* (not substr, which can throw: the C++ library is not linked) */
    std::string_view before(text.data(), length);
    if (numeric || of_character) {
        if (!at || at >= length)
            return context.not_yet(token, "lex.ext",
                                   "this user-defined-literal");
        before = {text.data(), at};
        suffix = {text.data() + at, length - at};
    }
    Name name = context.literal_operator_name(suffix);
    auto found = NameLookup(context).unqualified(name, token);
    if (!found)
        return found.failure();
    /* [ext:gnu_complex]: the imaginary suffixes, when no operator is
       named by one */
    if (found->empty() && numeric &&
        context.integer_literal_type(token) !=
            Type::fundamental(FundamentalType::None)) {
        bool floating = context.integer_literal_type(token).is_floating_point();
        return imaginary_literal(token, floating);
    }
    if (found->empty()) {
        auto argument = literal_type(token, before, of_character);
        if (!argument)
            return argument.failure();
        return no_literal_operator(context, token, name, numeric, *argument);
    }
    ScratchFrame<Expression> arguments(context.scratch);
    ScratchFrame<SyntaxElement> written(context.scratch);
    OwnedArray<TemplateArgument> characters;
    Optional<CheckedSpan<const TemplateArgument>> substituted;
    if (numeric) {
        /* the literal without its ud-suffix and separators */
        OwnedBuffer digits;
        for (char c : before)
            if (c != '\'')
                common::buffer_append(digits.get(), &c, 1);
        std::string_view n(digits.data(), digits.size());
        bool floating = is_floating(n);
        /* /3, /4: the cooked operator, else a raw one or a template's */
        Type text_type =
            context.pointer_to(Type::fundamental(FundamentalType::Char)
                                   .qualified({.const_ = true}));
        bool raw = takes(context, *found, text_type);
        Type cooked = Type::fundamental(FundamentalType::UnsignedLongLongInt);
        if (floating)
            cooked = Type::fundamental(FundamentalType::LongDouble);
        if (takes(context, *found, cooked)) {
            ConstantValue value = context.long_double_of(n);
            LiteralCategory category = LiteralCategory::Floating;
            if (!floating) {
                auto integer = integer_of(n);
                if (!integer)
                    return context.not_yet(token, "lex.ext",
                                           "a user-defined integer literal "
                                           "past 64 bits");
                value = ConstantValue::of(*integer);
                category = LiteralCategory::Integer;
            }
            arguments.append(new (context) LiteralExpression(token, cooked,
                                                             value, category));
        } else if (raw && template_count(*found, true)) {
            return context.ill_formed(token, "lex.ext",
                                      "both a raw literal operator and a "
                                      "literal operator template take this "
                                      "literal");
        } else if (raw) {
            /* operator "" X("n"): /3, the source characters, digit
               separators too */
            arguments.append(made_string_literal(context,
                                                 context.location(token),
                                                 before.data(), before.size()));
        } else if (template_count(*found, true)) {
            /* operator "" X<'c1', 'c2', ..., 'ck'>(), digit separators
               too ([impl.clang]) */
            Type character = Type::fundamental(FundamentalType::Char);
            for (char c : before)
                characters.append(context.value_argument(
                    character,
                    ConstantValue::of(static_cast<unsigned char>(c))));
            substituted = CheckedSpan<const TemplateArgument>{
                characters.data(), characters.size()};
        } else {
            return no_literal_operator(context, token, name, true, cooked);
        }
    } else if (of_character) {
        auto value = integral_literal(token, LiteralCategory::Character);
        if (!value)
            return value;
        if (!takes(context, *found, value->type()))
            return no_literal_operator(context, token, name, false,
                                       value->type());
        arguments.append(*value);
    } else {
        /* /5: operator "" X<str>(), else operator "" X(str, len) */
        auto value = string_literal(token);
        if (!value)
            return value;
        Optional<TemplateArgument> of_template;
        if (template_count(*found, false)) {
            auto argument = string_argument(token, *found, *value);
            if (!argument)
                return argument.failure();
            of_template = *argument;
        }
        if (of_template) {
            characters.append(*of_template);
            substituted = CheckedSpan<const TemplateArgument>{
                characters.data(), characters.size()};
        } else {
            arguments.append(*value);
            arguments.append(new (context) LiteralExpression(
                token, Type::fundamental(context.size_type()),
                context.string_literal_units(token).count,
                LiteralCategory::Integer));
        }
    }
    return named_call(token, context.location(token), name, *found, false,
                      arguments, written, none_value, substituted);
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
    /* [ext:clang_bit_int] (C23 6.4.4.1): of a __wb literal, the _BitInt of
       the fewest bits that hold its value, two at least when signed */
    FundamentalType which = type.fundamental_type();
    if (which == FundamentalType::BitPreciseInt ||
        which == FundamentalType::UnsignedBitPreciseInt) {
        common::BigInteger number = context.integer_literal_number(token);
        bool is_unsigned = which == FundamentalType::UnsignedBitPreciseInt;
        auto width = static_cast<unsigned>(number.bits());
        if (!is_unsigned)
            width++;
        width = std::max(width, 2U - static_cast<unsigned>(is_unsigned));
        which = bit_int_type(width, is_unsigned);
        return new (context) LiteralExpression(
            token, Type::fundamental(which),
            context.kept_big_integer(number, which), category);
    }
    if (!type.is_integral())
        return context.not_yet(token, "lex.literal", "this literal");
    return new (context) LiteralExpression(
        token, type,
        context.integral_value(context.integer_literal_value(token),
                               type.fundamental_type()),
        category);
}

/* [ext:gnu_complex]: an imaginary constant is the complex value of real
   part zero and of the literal's value, its parts of the type the literal
   has without its i or j */
Analysed<Expression> ExpressionRules::imaginary_literal(SyntaxElement token,
                                                        bool floating)
{
    if (floating)
        return imaginary_of(token, floating_literal(token), floating);
    return imaginary_of(
        token, integral_literal(token, LiteralCategory::Integer), floating);
}

Analysed<Expression> ExpressionRules::imaginary_of(SyntaxElement token,
                                                   Analysed<Expression> value,
                                                   bool floating)
{
    if (!value)
        return value;
    Type part = value->type().unqualified();
    if (part.is_int128() || is_bit_int(part.fundamental_type()))
        return context.not_yet(token, "ext:gnu_complex",
                               "an imaginary constant of this type");
    ScratchFrame<Expression> parts(context.scratch);
    parts.append(Expression(new (context) LiteralExpression(
        token, part, ConstantValue::of(0), value->literal_category())));
    parts.append(*value);
    return Expression(new (context) ComplexInitialization(
        token, context.complex_of(part), parts));
}

/* [lex.string]/6, /7, /10, /11: "array of n const char" (char8_t, char16_t,
   char32_t, wchar_t by its encoding-prefix), "where n is the size of the
   string": its code units and, /12, the '\0' appended to them */
Analysed<Expression> ExpressionRules::string_literal(SyntaxElement token)
{
    if (context.is_embedded(token))
        return context.not_yet(token, "dcl.init.list",
                               "#embed in this place of a braced-init-list");
    Type character = Type::fundamental(context.string_literal_type(token));
    if (!character.is_integral())
        return context.not_yet(token, "lex.string", "this string-literal");
    StringUnits units = context.string_literal_units(token);
    return new (context) StringLiteralExpression(
        token,
        context.array_of(character.qualified({.const_ = true}),
                         Optional<uint64_t>(units.count + 1)),
        units);
}

/* [lex.fcon]/1: "The type of a floating-point-literal is determined by its
   floating-point-suffix as specified in Table 10"; the lexer has chosen it
   and computed the value */
Analysed<Expression> ExpressionRules::floating_literal(SyntaxElement token)
{
    Type type = context.integer_literal_type(token);
    auto value = context.floating_literal_value(token);
    if (!value)
        return context.not_yet(token, "lex.fcon",
                               "this floating-point-literal");
    return new (context)
        LiteralExpression(token, type, *value, LiteralCategory::Floating);
}

} // namespace cplusplus::sema

} // extern "C++"

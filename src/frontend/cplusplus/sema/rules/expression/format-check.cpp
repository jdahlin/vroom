/*
 * format-check.cpp: clang's -Wformat ([impl.clang]): a call's printf format
 * string against its arguments (frontend/format-check.h's client).
 */
module;

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string_view>

module cplusplus;

import :internal;
import :context;
import :model;
import :rules_expression;

extern "C++" {

namespace cplusplus::sema
{

namespace
{

using frontend::FormatArgument;

FormatArgument pointer_class(Type to)
{
    switch (to.fundamental_type()) {
    case FundamentalType::Char:
        if (to.is_const())
            return FormatArgument::PointerConstChar;
        return FormatArgument::PointerChar;
    case FundamentalType::SignedChar:
        return FormatArgument::PointerSignedChar;
    case FundamentalType::UnsignedChar:
        return FormatArgument::PointerUnsignedChar;
    case FundamentalType::ShortInt:
        return FormatArgument::PointerShort;
    case FundamentalType::Int:
        return FormatArgument::PointerInt;
    case FundamentalType::UnsignedInt:
        return FormatArgument::PointerUnsignedInt;
    case FundamentalType::LongInt:
        return FormatArgument::PointerLong;
    case FundamentalType::LongLongInt:
        return FormatArgument::PointerLongLong;
    case FundamentalType::WcharT:
        return FormatArgument::PointerWchar;
    case FundamentalType::Void:
        return FormatArgument::PointerVoid;
    default:
        return FormatArgument::PointerOther;
    }
}

/* ([dcl.enum]: a scoped enumeration's is no integer: clang says nothing) */
FormatArgument argument_class(Type type)
{
    if (type.as_class())
        return FormatArgument::Class;
    if (auto array = type.as_array())
        return pointer_class(array->element());
    if (auto pointer = type.as_pointer())
        return pointer_class(pointer->pointee());
    if (type.is_scoped_enumeration())
        return FormatArgument::None;
    switch (type.representation()) {
    case FundamentalType::Bool:
        return FormatArgument::Bool;
    case FundamentalType::Char:
        return FormatArgument::Char;
    case FundamentalType::SignedChar:
        return FormatArgument::SignedChar;
    case FundamentalType::UnsignedChar:
        return FormatArgument::UnsignedChar;
    case FundamentalType::ShortInt:
        return FormatArgument::Short;
    case FundamentalType::UnsignedShortInt:
        return FormatArgument::UnsignedShort;
    case FundamentalType::Int:
        return FormatArgument::Int;
    case FundamentalType::UnsignedInt:
        return FormatArgument::UnsignedInt;
    case FundamentalType::LongInt:
        return FormatArgument::Long;
    case FundamentalType::UnsignedLongInt:
        return FormatArgument::UnsignedLong;
    case FundamentalType::LongLongInt:
        return FormatArgument::LongLong;
    case FundamentalType::UnsignedLongLongInt:
        return FormatArgument::UnsignedLongLong;
    case FundamentalType::Int128:
        return FormatArgument::Int128;
    case FundamentalType::UnsignedInt128:
        return FormatArgument::UnsignedInt128;
    case FundamentalType::Float:
        return FormatArgument::Float;
    case FundamentalType::Double:
        return FormatArgument::Double;
    case FundamentalType::LongDouble:
        return FormatArgument::LongDouble;
    case FundamentalType::StdNullptrT:
        return FormatArgument::PointerVoid;
    default:
        return FormatArgument::None;
    }
}

class CallClient final : public frontend::FormatClient
{
  public:
    CallClient(Context &context, Location literal,
               CheckedSpan<const Expression> operands)
        : context(context), literal(literal), operands(operands)
    {
    }

    frontend::FormatOperand operand(uint32_t i) override
    {
        Type type = operands[i].type().loaded_type();
        return {.type = argument_class(type),
                .is_enumeration = type.is_enumeration()};
    }

    void name_operand(uint32_t i, char *out, size_t size) override
    {
        Type type = operands[i].type().loaded_type();
        if (auto array = type.as_array())
            type = context.pointer_to(array->element());
        type = type.unqualified();
        if (type.is_enumeration())
            type = Type::fundamental(type.representation());
        if (type == Type::fundamental(FundamentalType::StdNullptrT))
            type = context.pointer_to(Type::fundamental(FundamentalType::Void));
        DiagnosticText text;
        context.format(text, "'{}'", type);
        snprintf(out, size, "%s", text.text());
    }

    /* (a warning is at the literal, whatever is written in it) */
    bool is_written(uint32_t, uint32_t) override
    {
        return true;
    }

    bool report(const frontend::FormatFinding &finding) override
    {
        Location at = literal;
        if (!finding.at_byte)
            at = operands[finding.argument].where();
        context.warning(at, finding.group, finding.message);
        if (*finding.fix)
            context.note(at, "write '{}' instead", finding.fix);
        return true;
    }

    void suggest_long_long(uint32_t) override
    {
        context.note(literal, "did you mean to use 'll'?");
    }

  private:
    Context &context;
    Location literal;
    CheckedSpan<const Expression> operands;
};

/* what `e` was written as, a constant variable its initializer */
Optional<Expression> format_literal(Expression e)
{
    e = e.without_conversions();
    if (e.kind() == ExpressionKind::Name) {
        auto named = e.declaration();
        if (!named)
            return none_value;
        auto variable = named->as_variable();
        if (!variable)
            return none_value;
        Type type = variable->type();
        if (auto array = type.as_array())
            type = array->element();
        auto initializer = variable->initializer();
        if (!type.is_const() || !initializer)
            return none_value;
        e = initializer->without_conversions();
        /* ([dcl.init.string]/1: an array's is a copy of the literal) */
        if (e.kind() == ExpressionKind::LvalueToRvalue && e.type().as_array())
            e = e.operand();
    }
    if (e.kind() != ExpressionKind::StringLiteral)
        return none_value;
    auto characters = e.type().as_array();
    if (!characters || characters->element().unqualified() !=
                           Type::fundamental(FundamentalType::Char))
        return none_value;
    return e;
}

} // namespace

/* which parameter of `f` is a printf format: its attribute's, or a C library
   function's */
frontend::FormatPlace ExpressionRules::format_place(Function f) const
{
    if (auto kept = Declaration(f).kept_attributes();
        kept && kept->advice.format.format)
        return kept->advice.format;
    if (!f.name().is_identifier() || !f.has_c_language_linkage())
        return {};
    size_t length = 0;
    const char *spelled = context.spelling(f.name(), &length);
    std::string_view name(spelled, length);
    constexpr std::string_view builtin = "__builtin_";
    if (name.starts_with(builtin))
        name.remove_prefix(builtin.size());
    return frontend::library_format_place(name);
}

void ExpressionRules::check_format(Function f,
                                   CheckedSpan<const Expression> arguments)
{
    frontend::FormatPlace place = format_place(f);
    if (!place.format)
        return;
    /* (the attribute counts a member function's object) */
    uint32_t object = 0;
    if (f.is_called_on_object() && !f.has_explicit_object())
        object = 1;
    uint32_t format = place.format - 1U - object;
    if (place.format <= object || format >= arguments.size())
        return;
    uint32_t first = arguments.size();
    if (place.first)
        first = place.first - 1U - object;
    if (first > arguments.size() || (place.first && place.first <= object))
        return;
    for (uint32_t i = first; i < arguments.size(); i++)
        if (arguments[i].is_type_dependent())
            return;
    Expression written = arguments[format];
    if (written.is_type_dependent() || written.is_value_dependent())
        return;
    auto literal = format_literal(written);
    if (!literal) {
        Expression value = written.without_conversions();
        bool named = value.kind() == ExpressionKind::Name ||
                     value.kind() == ExpressionKind::Member;
        Type type = value.type();
        if (auto array = type.as_array())
            type = array->element();
        if (place.first && first == arguments.size() && named &&
            !type.is_const()) {
            context.warning(written.where(), "format-security",
                            "format string is not a string literal "
                            "(potentially insecure)");
            context.note(written.where(),
                         "treat the string as an argument to avoid this");
        }
        return;
    }
    /* (to its first null character) */
    StringUnits units = literal->string_units();
    OwnedArray<char> text;
    for (uint32_t i = 0; i < units.count; i++) {
        auto unit = static_cast<char>(context.code_unit(units, i));
        if (!unit)
            break;
        text.append(unit);
    }
    CheckedSpan<const Expression> operands(arguments.data() + first,
                                           arguments.size() - first);
    CallClient client(context, literal->where(), operands);
    frontend::check_format({.target = context.format_target(),
                            .text = {text.data(), text.size()},
                            .arguments = static_cast<uint32_t>(operands.size()),
                            .has_arguments = place.first != 0},
                           client);
}

} // namespace cplusplus::sema

} // extern "C++"

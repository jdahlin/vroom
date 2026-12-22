/*
 * va-arg.cpp: [ext:gnu_va_arg] __builtin_va_arg(list, type), what
 * <stdarg.h>'s va_arg expands to ([cstdarg.syn]).
 */
#include "builtin-signatures.h"
#include "constant-expression.h"
#include "expressions.h"
#include "../conversion/standard-conversions.h"
#include "../declaration/declarations.h"
#include "../initialization/initialization.h"
#include "../template/templates.h"

namespace cplusplus::sema2
{

static const BuiltinDescriptor &va_arg_row()
{
    for (const BuiltinDescriptor &row : builtin_table)
        if (row.id == BuiltinId::VaArg)
            return row;
    VBUG("no row of __builtin_va_arg");
}

/* the type the default argument promotions ([expr.call]/12) passed an
   argument of `type` as; none: one no ellipsis passes yet */
static Optional<Type> promoted_argument(Context &context, Type type)
{
    if (type.as_pointer())
        return type;
    if (auto of = type.as_class()) {
        if (!type.is_complete() || of->has_nontrivial_copy() ||
            of->has_nontrivial_destructor())
            return none_value;
        return type;
    }
    if (type.is_floating_point()) {
        if (type.fundamental_type() == FundamentalType::Float)
            return Type::fundamental(FundamentalType::Double);
        return type;
    }
    if (!type.is_integral() && !type.is_enumeration())
        return none_value;
    if (context.width(type.representation()) >=
            context.width(FundamentalType::Int) &&
        type.representation() != FundamentalType::Bool)
        return type;
    if (type.is_scoped_enumeration())
        return none_value;
    return Type::fundamental(
        ConversionRules(context).promoted(type.representation()));
}

Analysed<Expression>
ExpressionRules::va_arg_expression(GnuVaArgExpression written)
{
    syntax::GnuVaArgParts parts = syntax::va_arg_parts(written);
    auto list = expression(parts.list);
    if (!list && context.is_trapping())
        return list.failure();
    auto named = DeclarationRules(context).type_id(parts.type);
    Failures failures;
    failures.add(list);
    failures.add(named);
    if (failures)
        return failures.failed();
    return va_arg_value(context.location(written), parts.list, *list, *named);
}

/* ... `list` and the type `named` analysed, as written or as an
   instantiation substituted them */
Analysed<Expression> ExpressionRules::va_arg_value(Location place,
                                                   SyntaxElement list_written,
                                                   Expression list,
                                                   Type type_named)
{
    Type named = type_named;
    if (named.is_dependent() || list.is_type_dependent()) {
        ScratchFrame<Expression> operands(context.scratch);
        operands.append(list);
        return made_dependent(place, DependentForm::VaArg, 0, operands.span(),
                              named);
    }
    if (auto of = named.as_class()) {
        auto completed = TemplateRules(context).complete(*of);
        if (!completed)
            return completed.failure();
    }
    Type type = named.unqualified();
    auto passed = promoted_argument(context, type);
    if (!passed)
        return context.not_yet(place, "ext:gnu_va_arg",
                               "a va_arg of this type");
    const BuiltinDescriptor &row = va_arg_row();
    ScratchFrame<Expression> arguments(context.scratch);
    arguments.append(list);
    ScratchFrame<Type> parameters(context.scratch);
    auto taken = BuiltinSignatures(context, row, place, arguments, parameters)
                     .argument_lists(1);
    if (!taken)
        return taken.failure();
    Function function = context.builtin_function(
        row, place, context.name_of(row.spelling), *passed, parameters.span());
    InitializationRules initialization(
        context, {.kind = InitializedEntity::Kind::Argument,
                  .written = list_written,
                  .place = place});
    auto converted = initialization.copy_initialize(parameters[0], list);
    if (!converted)
        return converted.failure();
    ScratchFrame<Expression> given(context.scratch);
    given.append(*converted);
    Expression read = new (context) CallExpression(place, function, given);
    if (*passed == type)
        return read;
    /* (clang reads nothing and traps there: the behavior is undefined) */
    if (type.is_enumeration())
        return new (context)
            ConversionExpression(read, type, ConversionKind::Integral);
    auto narrowed = ConversionRules(context).arithmetic(read, type);
    if (!narrowed)
        return narrowed.failure();
    if (!*narrowed)
        return context.not_yet(place, "ext:gnu_va_arg",
                               "a va_arg of this type");
    return **narrowed;
}

} // namespace cplusplus::sema2

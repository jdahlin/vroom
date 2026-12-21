/*
 * builtin-call.cpp: [impl.clang] calls of the builtins no declaration
 * names, by the generated builtin_table.  The custom-checked ones and
 * __builtin_is_constant_evaluated are rules here; the others are functions
 * declared on first use, so that arguments convert as of any call.
 */
#include "expressions.h"
#include "constant-expression.h"
#include "../../context/expression-nodes.h"
#include "../overload/overload-resolution.h"

namespace cplusplus::sema2
{

static Optional<const BuiltinDescriptor &>
spelled_builtin(const Context &context, Name name)
{
    size_t length = 0;
    const char *spelled = context.spelling(name, &length);
    for (const BuiltinDescriptor &entry : builtin_table)
        if (length == strlen(entry.spelling) &&
            memcmp(spelled, entry.spelling, length) == 0)
            return entry;
    return none_value;
}

static Type builtin_type(Context &context, BuiltinType type)
{
    switch (type) {
    case BuiltinType::Bool:
        return Type::fundamental(FundamentalType::Bool);
    case BuiltinType::Int:
        return Type::fundamental(FundamentalType::Int);
    case BuiltinType::LongInt:
        return Type::fundamental(FundamentalType::LongInt);
    case BuiltinType::Size:
        return Type::fundamental(context.size_type());
    case BuiltinType::VoidPointer:
        return context.pointer_to(Type::fundamental(FundamentalType::Void));
    case BuiltinType::ConstVoidPointer:
        return context.pointer_to(Type::fundamental(FundamentalType::Void)
                                      .qualified({.const_ = true}));
    case BuiltinType::ConstCharPointer:
        return context.pointer_to(Type::fundamental(FundamentalType::Char)
                                      .qualified({.const_ = true}));
    case BuiltinType::None:
        break;
    }
    VBUG("a custom-checked builtin's type");
}

/* [impl.clang]: clang folds some reads of a const variable that no
   constant expression may read ([expr.const]/4), so an operand with one
   that has no value here is not decided */
static bool reads_const_variable(Expression e)
{
    uint32_t reads = 0;
    if (e.kind() == ExpressionKind::Name) {
        auto variable = e.named().as_variable();
        if (variable && variable->type().is_const())
            reads++;
    }
    for (Expression operand : e.operands())
        if (reads_const_variable(operand))
            reads++;
    return reads != 0;
}

Analysed<Optional<Expression>>
ExpressionRules::builtin_call(SyntaxElement callee, Location place, Name name,
                              const ScratchFrame<Expression> &arguments,
                              const ScratchFrame<SyntaxElement> &written)
{
    Optional<const BuiltinDescriptor &> builtin =
        spelled_builtin(context, name);
    if (!builtin)
        return Optional<Expression>(none_value);
    if (arguments.size() != builtin->arguments)
        return context.ill_formed(place, "expr.call",
                                  "a builtin called with {} arguments, not "
                                  "{}",
                                  arguments.size(),
                                  static_cast<uint32_t>(builtin->arguments));
    switch (builtin->id) {
    case BuiltinId::AddressOf: {
        /* (the built-in &, whatever the operand's class overloads) */
        auto address = address_or_indirection(place, false, arguments[0]);
        if (!address)
            return address.failure();
        return Optional<Expression>(*address);
    }
    case BuiltinId::ConstantP: {
        Expression operand = arguments[0];
        if (operand.is_value_dependent() || operand.is_type_dependent())
            return context.not_yet(place, "temp.dep.constexpr",
                                   "__builtin_constant_p of a dependent "
                                   "operand");
        uint64_t constant = 0;
        /* (an object of class type is no constant to it) */
        if (operand.kind() == ExpressionKind::StringLiteral) {
            constant = 1;
        } else if (!operand.type().as_class()) {
            if (!operand.is_prvalue())
                operand = new (context) LvalueToRvalue{operand};
            ConstantExpressionRules rules(context);
            auto value = rules.evaluate(
                operand, ConstantExpressionRules::Report::Nothing);
            if (!value)
                return value.failure();
            if (*value)
                constant = 1;
            else if (rules.refused_quietly())
                return context.not_yet(place, "expr.const",
                                       "__builtin_constant_p of this "
                                       "operand");
            else if (reads_const_variable(operand))
                return context.not_yet(place, "expr.const",
                                       "__builtin_constant_p of a const "
                                       "variable's value");
        }
        return Optional<Expression>(new (context) LiteralExpression(
            place, Type::fundamental(FundamentalType::Int), constant,
            LiteralCategory::Integer));
    }
    /* [meta.const.eval] */
    case BuiltinId::IsConstantEvaluated:
        return Optional<Expression>(new (context) TypeTraitExpression(
            place, Type::fundamental(FundamentalType::Bool), 0,
            TypeTraitKind::IsConstantEvaluated, {}));
    case BuiltinId::Expect:
    case BuiltinId::Alloca:
    case BuiltinId::MemCmp:
    case BuiltinId::MemChr:
    case BuiltinId::MemCpy:
    case BuiltinId::MemMove:
    case BuiltinId::MemSet:
    case BuiltinId::StrCmp:
    case BuiltinId::StrLen:
        break;
    case BuiltinId::None:
        VBUG("no builtin in the table");
    }
    ScratchFrame<Type> types(context.scratch);
    for (uint32_t i = 0; i < builtin->arguments; i++)
        types.append(builtin_type(context, builtin->parameters[i]));
    Function function = context.builtin_function(
        *builtin, place, name, builtin_type(context, builtin->returns),
        types.span());
    OverloadResolution resolution(context, place, name, arguments);
    resolution.consider(function);
    ScratchFrame<ConversionSequence> sequences(context.scratch);
    auto best = resolution.best_viable_function(sequences);
    if (!best)
        return best.failure();
    ScratchFrame<Type> parameters(context.scratch);
    for (Parameter parameter : best->parameters())
        parameters.append(parameter.type);
    ScratchFrame<Expression> converted(context.scratch);
    auto passed = pass_arguments(callee, place, parameters, arguments, written,
                                 sequences, 0, &converted);
    if (!passed)
        return passed.failure();
    return Optional<Expression>(new (context)
                                    CallExpression(place, *best, converted));
}

} // namespace cplusplus::sema2

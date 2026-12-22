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

static bool is_int128(Type type)
{
    return type.is_integral() &&
           (type.representation() == FundamentalType::Int128 ||
            type.representation() == FundamentalType::UnsignedInt128);
}

static Type builtin_type(Context &context, BuiltinType type)
{
    switch (type) {
    case BuiltinType::Void:
        return Type::fundamental(FundamentalType::Void);
    case BuiltinType::Bool:
        return Type::fundamental(FundamentalType::Bool);
    case BuiltinType::Int:
        return Type::fundamental(FundamentalType::Int);
    case BuiltinType::LongInt:
        return Type::fundamental(FundamentalType::LongInt);
    case BuiltinType::LongLongInt:
        return Type::fundamental(FundamentalType::LongLongInt);
    case BuiltinType::Float:
        return Type::fundamental(FundamentalType::Float);
    case BuiltinType::Double:
        return Type::fundamental(FundamentalType::Double);
    case BuiltinType::LongDouble:
        return Type::fundamental(FundamentalType::LongDouble);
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

Analysed<Expression> ExpressionRules::constant_probe(Location place,
                                                     Expression operand)
{
    /* (an object of class type is no constant to it) */
    bool scalar = !operand.type().as_class() &&
                  operand.kind() != ExpressionKind::StringLiteral;
    if (scalar && !operand.is_prvalue())
        operand = new (context) LvalueToRvalue{operand};
    bool constant = operand.kind() == ExpressionKind::StringLiteral;
    if (scalar && !operand.is_value_dependent()) {
        ConstantExpressionRules rules(context);
        constant = rules.probe(operand);
        if (!constant && rules.refused_quietly())
            return context.not_yet(place, "expr.const",
                                   "__builtin_constant_p of this operand");
    }
    return Expression(new (context) ConstantProbeNode(
        place, Type::fundamental(FundamentalType::Int), operand, constant));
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
    ScratchFrame<Type> types(context.scratch);
    Type returns = Type::fundamental(FundamentalType::Void);
    switch (builtin->id) {
    case BuiltinId::AddressOf: {
        /* (the built-in &, whatever the operand's class overloads) */
        auto address =
            built_in_address_or_indirection(place, false, arguments[0]);
        if (!address)
            return address.failure();
        return Optional<Expression>(*address);
    }
    case BuiltinId::ConstantP: {
        auto probed = constant_probe(place, arguments[0]);
        if (!probed)
            return probed.failure();
        return Optional<Expression>(*probed);
    }
    /* [meta.const.eval] */
    case BuiltinId::IsConstantEvaluated:
        return Optional<Expression>(new (context) TypeTraitExpression(
            place, Type::fundamental(FundamentalType::Bool), 0,
            TypeTraitKind::IsConstantEvaluated, {}));
    case BuiltinId::Popcountg: {
        Type operand = arguments[0].type();
        if (operand.is_dependent() || operand.as_enumeration() ||
            is_int128(operand))
            return context.not_yet(place, "expr.call",
                                   "__builtin_popcountg of this type");
        if (!operand.is_integral() ||
            context.is_signed(operand.representation()))
            return context.ill_formed(place, "expr.call",
                                      "__builtin_popcountg of '{}', no "
                                      "unsigned integer type",
                                      operand);
        types.append(operand.unqualified());
        returns = Type::fundamental(FundamentalType::Int);
        break;
    }
    case BuiltinId::MulOverflow: {
        for (uint32_t i = 0; i < 2; i++) {
            Type operand = arguments[i].type();
            if (operand.is_dependent() || operand.as_enumeration() ||
                is_int128(operand))
                return context.not_yet(place, "expr.call",
                                       "__builtin_mul_overflow of this type");
            if (!operand.is_integral())
                return context.ill_formed(place, "expr.call",
                                          "__builtin_mul_overflow of '{}', "
                                          "no integer type",
                                          operand);
            types.append(operand.unqualified());
        }
        /* [conv.array]/1: an array is its first element's address */
        Optional<Type> pointee;
        if (auto pointer = arguments[2].type().as_pointer())
            pointee = pointer->pointee();
        else if (auto array = arguments[2].type().as_array())
            pointee = array->element();
        if (!pointee || !pointee->is_integral() || pointee->is_const())
            return context.ill_formed(place, "expr.call",
                                      "__builtin_mul_overflow's result in "
                                      "'{}', no pointer to a non-const "
                                      "integer",
                                      arguments[2].type());
        if (is_int128(*pointee) ||
            pointee->representation() == FundamentalType::Bool)
            return context.not_yet(place, "expr.call",
                                   "__builtin_mul_overflow into this type");
        types.append(context.pointer_to(*pointee));
        returns = Type::fundamental(FundamentalType::Bool);
        break;
    }
    case BuiltinId::CoroutinePromise:
        /* [ext:clang_builtin_functions]: the alignment and the direction
           are part of the operation (a dependent one is checked in the
           instance) */
        for (uint32_t i = 1; i < 3; i++) {
            if (arguments[i].is_type_dependent() ||
                arguments[i].is_value_dependent())
                continue;
            ConstantExpressionRules rules(context);
            if (rules.probe(arguments[i]))
                continue;
            if (rules.refused_quietly())
                return context.not_yet(place, "expr.const",
                                       "this argument of "
                                       "__builtin_coro_promise");
            return context.ill_formed(arguments[i].where(), "expr.call",
                                      "argument to '__builtin_coro_promise' "
                                      "must be a constant integer");
        }
        [[fallthrough]];
    case BuiltinId::CoroutineResume:
    case BuiltinId::CoroutineDestroy:
    case BuiltinId::CoroutineDone:
    case BuiltinId::CoroutineNoop:
    case BuiltinId::Expect:
    case BuiltinId::Alloca:
    case BuiltinId::MemCmp:
    case BuiltinId::MemChr:
    case BuiltinId::MemCpy:
    case BuiltinId::MemMove:
    case BuiltinId::MemSet:
    case BuiltinId::StrCmp:
    case BuiltinId::StrLen:
    case BuiltinId::LAbs:
    case BuiltinId::LLAbs:
    case BuiltinId::Fabs:
    case BuiltinId::Fabsf:
    case BuiltinId::Fabsl:
        for (uint32_t i = 0; i < builtin->arguments; i++)
            types.append(builtin_type(context, builtin->parameters[i]));
        returns = builtin_type(context, builtin->returns);
        break;
    case BuiltinId::None:
        VBUG("no builtin in the table");
    }
    Function function =
        context.builtin_function(*builtin, place, name, returns, types.span());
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

/*
 * builtin-call.cpp: [impl.clang] calls of the builtins no declaration
 * names.  __builtin_addressof and __builtin_constant_p are rules of their
 * operand; the others are functions declared on first use, so that
 * arguments convert as of any call.
 */
#include "expressions.h"
#include "constant-expression.h"
#include "../../context/expression-nodes.h"
#include "../overload/overload-resolution.h"

namespace cplusplus::sema2
{

enum class BuiltinSpelled : uint8_t {
    Expect,
    Alloca,
    AddressOf,
    ConstantP,
};

struct BuiltinSpelling {
    const char *name;
    BuiltinSpelled builtin;
    uint32_t arguments;
};

constexpr std::array builtin_spellings = {
    BuiltinSpelling{.name = "__builtin_expect",
                    .builtin = BuiltinSpelled::Expect,
                    .arguments = 2},
    BuiltinSpelling{.name = "__builtin_alloca",
                    .builtin = BuiltinSpelled::Alloca,
                    .arguments = 1},
    BuiltinSpelling{.name = "__builtin_addressof",
                    .builtin = BuiltinSpelled::AddressOf,
                    .arguments = 1},
    BuiltinSpelling{.name = "__builtin_constant_p",
                    .builtin = BuiltinSpelled::ConstantP,
                    .arguments = 1},
};

static Optional<BuiltinSpelling> spelled_builtin(const Context &context,
                                                 Name name)
{
    size_t length = 0;
    const char *spelled = context.spelling(name, &length);
    for (const BuiltinSpelling &entry : builtin_spellings)
        if (length == strlen(entry.name) &&
            memcmp(spelled, entry.name, length) == 0)
            return entry;
    return none_value;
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
    Optional<BuiltinSpelling> spelled = spelled_builtin(context, name);
    if (!spelled)
        return Optional<Expression>(none_value);
    if (arguments.size() != spelled->arguments)
        return context.ill_formed(place, "expr.call",
                                  "a builtin called with {} arguments, not "
                                  "{}",
                                  arguments.size(), spelled->arguments);
    switch (spelled->builtin) {
    case BuiltinSpelled::AddressOf: {
        /* (the built-in &, whatever the operand's class overloads) */
        auto address = address_or_indirection(place, false, arguments[0]);
        if (!address)
            return address.failure();
        return Optional<Expression>(*address);
    }
    case BuiltinSpelled::ConstantP: {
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
            else if (reads_const_variable(operand))
                return context.not_yet(place, "expr.const",
                                       "__builtin_constant_p of a const "
                                       "variable's value");
        }
        return Optional<Expression>(new (context) LiteralExpression(
            place, Type::fundamental(FundamentalType::Int), constant,
            LiteralCategory::Integer));
    }
    case BuiltinSpelled::Expect:
    case BuiltinSpelled::Alloca:
        break;
    }
    Type long_ = Type::fundamental(FundamentalType::LongInt);
    std::array<Type, 2> types = {long_, long_};
    Type returns = long_;
    BuiltinFunction which = BuiltinFunction::Expect;
    if (spelled->builtin == BuiltinSpelled::Alloca) {
        which = BuiltinFunction::Alloca;
        types[0] = Type::fundamental(context.size_type());
        returns = context.pointer_to(Type::fundamental(FundamentalType::Void));
    }
    Function function = context.builtin_function(
        which, place, name, returns, {types.data(), spelled->arguments});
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

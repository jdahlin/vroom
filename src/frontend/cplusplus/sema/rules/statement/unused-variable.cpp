/*
 * unused-variable.cpp: clang's -Wunused-variable ([impl.clang]): the variables
 * of a function's blocks that nothing names, unless making or destroying one
 * may do something.
 */
module;

#include <stdint.h>
#include <stddef.h>
#include <string.h>

module cplusplus;

import :internal;
import :context;
import :model;
import :rules_statement;

extern "C++" {

namespace cplusplus::sema
{

namespace
{

/* what a variable is initialized with: a temporary's value, when it is a
   reference to one */
Optional<Expression> value_of(Variable v)
{
    auto initializer = v.initializer();
    if (v.type().as_reference() && initializer &&
        initializer->kind() == ExpressionKind::Materialize)
        return initializer->operand();
    return initializer;
}

/* whether an object of `c`, declared `at`, is made by a constructor that runs
   code: one whose call is no constant, as clang, which a constexpr
   constructor's may be too ([dcl.constexpr]/7, of a template) */
bool constructed(Context &context, Location at, Class c,
                 Optional<Expression> value)
{
    /* (no constructor is constexpr before C++11) */
    bool constexpr_ = context.has(LanguageFeature::ConstexprSpecifier);
    if (!value) {
        if (c.has_trivial_default_constructor())
            return false;
        /* (/7 of [dcl.init]: nor is one that leaves a scalar without a
           value) */
        if (!constexpr_ || !c.has_constexpr_default_constructor() ||
            !c.is_const_default_constructible())
            return true;
        value =
            Expression(new (context) ValueInitialized(at, Type::of_class(c)));
    } else {
        /* (which constructor is not known yet) */
        if (value->is_type_dependent())
            return true;
        if (value->kind() != ExpressionKind::Construct ||
            value->called().is_trivial())
            return false;
        if (value->is_value_dependent() || !constexpr_)
            return true;
    }
    Evaluator evaluator(context, EvaluationPurpose::Language);
    return evaluator.evaluate_result(*value).status != EvaluationStatus::Value;
}

/* whether `v`, named by nothing, is there for what it does or was said to be
   unused */
bool unused_for_a_reason(Context &context, Variable v)
{
    /* (C++26: a name-independent declaration) */
    if (v.name() == context.name_of("_") || v.use_advice().maybe_unused ||
        v.symbol_attributes().cleanup || v.is_initializer_refused())
        return true;
    auto value = value_of(v);
    Type type = v.type();
    if (type.as_reference() && value && value->is_prvalue())
        type = value->type();
    /* (known in each instantiation) */
    if (type.is_dependent())
        return true;
    type = type.element_type();
    if (auto e = type.as_enumeration())
        return Declaration(*e).use_advice().maybe_unused;
    auto c = type.as_class();
    if (!c)
        return false;
    UseAdvice of_type = Declaration(*c).use_advice();
    if (of_type.maybe_unused || !type.is_complete())
        return true;
    if (of_type.object)
        return false;
    return c->has_nontrivial_destructor() ||
           constructed(context, v.where(), *c, value);
}

} // namespace

void StatementRules::unused_variables(uint32_t from, uint32_t errors)
{
    if (context.errors() != errors || context.is_trapping()) {
        context.local_variables.truncate(from);
        return;
    }
    uint32_t end = context.local_variables.size();
    for (uint32_t i = from; i < end; i++) {
        Variable v = context.local_variable(i);
        /* [dcl.struct.bind]/1: the variable e, and the bindings after it */
        DiagnosticText names;
        bool referenced = v.is_referenced();
        uint32_t bindings = 0;
        /* (all of them name-independent: silent) */
        bool named = false;
        while (i + 1 < end && context.local_variable(i + 1).binding()) {
            Variable binding = context.local_variable(++i);
            referenced = referenced || binding.is_referenced() ||
                         binding.use_advice().maybe_unused;
            named = named || binding.name() != context.name_of("_");
            const char *pattern = ", {}";
            if (bindings++ == 0)
                pattern = "[{}";
            context.format(names, pattern, binding.name());
        }
        /* (the implementation's own, a range-based for's or an empty pack's) */
        bool unnamed = !bindings && (v.name() == Name(0) ||
                                     v.name() == context.name_of("[]"));
        if (referenced || unnamed || (bindings && !named) ||
            unused_for_a_reason(context, v))
            continue;
        if (bindings)
            names.append("]");
        else
            context.format(names, "{}", v.name());
        context.optional_warning(v.where(), "unused-variable",
                                 "unused variable '{}'", names.text());
    }
    context.local_variables.truncate(from);
}

} // namespace cplusplus::sema
} // extern "C++"

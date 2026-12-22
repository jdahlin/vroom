/*
 * equivalence.cpp: [temp.over.link]/6, /7: two function templates'
 * signatures compared, their types and expressions as
 * context/equivalence.h has them.
 */
#include "templates.h"

namespace cplusplus::sema2
{

Equivalence TemplateRules::equivalent(Type a, Type b)
{
    return sema2::equivalent(context, a, b);
}

Equivalence TemplateRules::equivalent(Expression a, Expression b)
{
    return sema2::equivalent(context, a, b);
}

Equivalence TemplateRules::equivalent(TemplateArgument a, TemplateArgument b)
{
    return sema2::equivalent(context, a, b);
}

bool TemplateRules::equivalent_parameters(Template a, Template b)
{
    if (a.parameter_count() != b.parameter_count())
        return false;
    for (uint32_t i = 0; i < a.parameter_count(); i++)
        if (a.parameter(i).kind != b.parameter(i).kind ||
            a.parameter(i).pack != b.parameter(i).pack)
            return false;
    return true;
}

/* [temp.over.link]/7: "Two function templates are equivalent if they are
   declared in the same scope, have the same name, have equivalent
   template-heads, and have return types, parameter lists, and trailing
   requires-clauses (if any) that are equivalent"; /6: a template-head's
   parameters by kind and pack (a non-type parameter's type is int) */
Equivalence TemplateRules::equivalent(Template a, Template b)
{
    if (!equivalent_parameters(a, b))
        return Equivalence::Different;
    Optional<Declaration> pa = a.pattern();
    Optional<Declaration> pb = b.pattern();
    if (!pa || !pb || !pa->as_function() || !pb->as_function())
        return Equivalence::Different;
    Function fa = *pa->as_function();
    Function fb = *pb->as_function();
    return equivalent(FunctionSignature{.returns = fa.return_type(),
                                        .parameters = fa.parameters(),
                                        .object = fa.object_qualifiers(),
                                        .constraints = a.constraints()},
                      FunctionSignature{.returns = fb.return_type(),
                                        .parameters = fb.parameters(),
                                        .object = fb.object_qualifiers(),
                                        .constraints = b.constraints()});
}

/* [temp.over.link]/6: "if either template-head has a requires-clause,
   they both have requires-clauses and the corresponding
   constraint-expressions are equivalent" (the joined constraints, then
   the trailing requires-clause apart, /7) */
Equivalence TemplateRules::equivalent(const TemplateConstraints &a,
                                      const TemplateConstraints &b)
{
    Equivalence result = equivalent(a.joined, b.joined);
    result = both(result, equivalent(a.requires_clause, b.requires_clause));
    return both(result, equivalent(a.trailing, b.trailing));
}

Equivalence TemplateRules::equivalent(Optional<Expression> a,
                                      Optional<Expression> b)
{
    if (a.has_value() != b.has_value())
        return Equivalence::Different;
    if (!a)
        return Equivalence::Same;
    return equivalent(*a, *b);
}

Equivalence TemplateRules::equivalent(const FunctionSignature &a,
                                      const FunctionSignature &b)
{
    if (a.parameters.size() != b.parameters.size() ||
        a.parameters.variadic() != b.parameters.variadic() ||
        !(a.object == b.object))
        return Equivalence::Different;
    Equivalence result = equivalent(a.returns, b.returns);
    result = both(result, equivalent(a.constraints, b.constraints));
    auto other = b.parameters.begin();
    for (Parameter parameter : a.parameters) {
        result = both(result, equivalent(parameter.type, (*other).type));
        ++other;
    }
    return result;
}

} // namespace cplusplus::sema2

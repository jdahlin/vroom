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

/* [temp.over.link]/6: "Two template-parameters are equivalent under the
   following conditions": the same kind, both packs or neither, "if they
   declare non-type template parameters, they have equivalent types", "if
   they declare template template parameters, their template parameters
   are equivalent" */
Equivalence TemplateRules::equivalent(TemplateParameter a, TemplateParameter b)
{
    if (a.kind != b.kind || a.pack != b.pack)
        return Equivalence::Different;
    if (a.template_ && b.template_)
        return equivalent_parameters(
            context.named_template(TemplateArgument::of_template(*a.template_)),
            context.named_template(
                TemplateArgument::of_template(*b.template_)));
    if (a.kind == TemplateParameterKind::NonType)
        return equivalent(context.bound_type(a.type),
                          context.bound_type(b.type));
    return Equivalence::Same;
}

Equivalence TemplateRules::equivalent_parameters(Template a, Template b)
{
    if (a.parameter_count() != b.parameter_count())
        return Equivalence::Different;
    Equivalence result = Equivalence::Same;
    for (uint32_t i = 0; i < a.parameter_count(); i++)
        result = both(result, equivalent(a.parameter(i), b.parameter(i)));
    return result;
}

/* [temp.over.link]/7: "Two function templates are equivalent if they are
   declared in the same scope, have the same name, have equivalent
   template-heads, and have return types, parameter lists, and trailing
   requires-clauses (if any) that are equivalent" */
Equivalence TemplateRules::equivalent(Template a, Template b, bool returns)
{
    Restore<Optional<Context::Depths>> compared(context.equivalent_depths,
                                                context.equivalent_depths);
    if (a.depth() != b.depth())
        context.equivalent_depths =
            Context::Depths{.a = a.depth(), .b = b.depth()};
    Equivalence heads = equivalent_parameters(a, b);
    if (heads == Equivalence::Different)
        return heads;
    Optional<Declaration> pa = a.pattern();
    Optional<Declaration> pb = b.pattern();
    if (!pa || !pb || !pa->as_function() || !pb->as_function())
        return Equivalence::Different;
    Function fa = *pa->as_function();
    Function fb = *pb->as_function();
    Type second = fb.declared_return_type();
    if (!returns && !Declaration(a).name().is_conversion())
        second = fa.declared_return_type();
    return both(
        heads,
        equivalent(FunctionSignature{.returns = fa.declared_return_type(),
                                     .parameters = fa.parameters(),
                                     .constraints = origin(a).constraints()},
                   FunctionSignature{.returns = second,
                                     .parameters = fb.parameters(),
                                     .constraints = origin(b).constraints()}));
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
        !(a.parameters.object_qualifiers() ==
          b.parameters.object_qualifiers()) ||
        !a.parameters.same_conditions(b.parameters))
        return Equivalence::Different;
    Equivalence result = equivalent(a.returns, b.returns);
    result = both(result, equivalent(a.constraints, b.constraints));
    auto other = b.parameters.begin();
    /* ([dcl.fct]/5: "any top-level cv-qualifiers modifying a parameter type
       are deleted when forming the function type") */
    for (Parameter parameter : a.parameters) {
        result = both(result, equivalent(parameter.type.unqualified(),
                                         (*other).type.unqualified()));
        ++other;
    }
    return result;
}

} // namespace cplusplus::sema2

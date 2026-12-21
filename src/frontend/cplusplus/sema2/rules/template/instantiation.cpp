/*
 * instantiation.cpp: [temp.inst] the definition of a specialization,
 * instantiated from its pattern when it is used.
 *
 * Order (sema1's, sema/instantiation.cpp): a specialization's
 * declaration is made where deduction names it, its definition where
 * overload resolution chooses it ([temp.inst]/4: "implicitly instantiated
 * when the specialization is referenced in a context that requires a
 * function definition to exist"), once; the instantiation is analysed in
 * the template's own scope, not the caller's.
 */
#include "templates.h"

namespace cplusplus::sema2
{

Checked TemplateRules::define(Function used)
{
    Optional<SpecializationIndex> specialization =
        context.specialization_of(used);
    if (!specialization || context.specialization_defined(*specialization))
        return done;
    Template of = context.specialization_of(*specialization);
    Function pattern = *of.pattern()->as_function();
    Optional<Statement> body = pattern.body();
    /* (a template defined after its use: not yet, [temp.point]/7 would
       define it at the end of the translation unit) */
    if (!body)
        return done;
    /* (marked first: a recursive call of the same specialization finds it
       defined) */
    context.define_specialization(*specialization);
    /* [temp.inst]/16: "There is an implementation-defined quantity that
       specifies the limit on the total depth of recursive
       instantiations"; sema1's and clang's 1024 */
    if (context.instantiation_depth >= 1024)
        return context.ill_formed(pattern.where(), "temp.inst",
                                  "recursive template instantiation "
                                  "exceeded maximum depth of 1024");
    Restore<uint32_t> deeper(context.instantiation_depth,
                             context.instantiation_depth + 1);
    Substitution substitution(
        context, of.depth(), context.specialization_arguments(*specialization));
    /* [temp.res]/1: the definition's names were bound where it is; the
       instantiation is in the template's scope, the parameters of the
       specialization in its function parameter scope */
    EnteredScope template_scope(context, pattern.scope());
    FunctionScope scope(context, used.return_type(), used.parameters(), used);
    Scope parameter_scope = context.scope();
    /* (the named parameters, in order, in both scopes) */
    auto instance_parameters = parameter_scope.begin();
    for (Declaration parameter : *pattern.parameter_scope()) {
        if (!parameter.as_variable())
            continue;
        while (!(*instance_parameters).as_variable())
            ++instance_parameters;
        substitution.rename(parameter, *instance_parameters);
        ++instance_parameters;
    }
    auto made = substitution.statement(*body);
    if (!made)
        return made.failure();
    context.define_function(used, *made, context.declared_parameters(used),
                            parameter_scope);
    return done;
}

} // namespace cplusplus::sema2

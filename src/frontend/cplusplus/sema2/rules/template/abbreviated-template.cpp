/*
 * abbreviated-template.cpp: [dcl.fct]/18, [dcl.spec.auto]/2 the template
 * parameters that the placeholders among a parameter-declaration-clause's
 * decl-specifiers invent, of a generic lambda ([expr.prim.lambda.closure]/3)
 * or of an abbreviated function template: added after the ones written in
 * a template-head, with the constraints their type-constraints introduce.
 */
#include "../declaration/declarations.h"
#include "../../syntax/lambda-expression.h"
#include <array>

namespace cplusplus::sema2
{

/* the parameter-declarations of a clause that have a placeholder */
struct PlaceholderList {
    ScratchFrame<DeclarationRules::PlaceholderParameter> *found;
    /* the clause's last parameter has one */
    bool last = false;
    void append(syntax::ParameterDeclaration one)
    {
        SyntaxElement placeholder = syntax::placeholder_parameter(one);
        last = static_cast<bool>(placeholder);
        if (last)
            found->append({.placeholder = placeholder,
                           .pack = syntax::declares_pack(one)});
    }
};

void DeclarationRules::placeholder_parameters(
    SyntaxRef clause, ScratchFrame<PlaceholderParameter> *found)
{
    PlaceholderList list{.found = found};
    (void)syntax::parameter_declarations(clause, &list);
    /* [dcl.fct]/22: an ellipsis at the end without a comma "is parsed as
       part of the abstract-declarator if the type of the parameter ...
       contains `auto`" */
    if (list.last && syntax::adjoining_ellipsis(clause)) {
        PlaceholderParameter one = (*found)[found->size() - 1];
        one.pack = true;
        found->set(found->size() - 1, one);
    }
}

/* [dcl.fct]/18: "one invented type template-parameter for each occurrence
   of a placeholder-type-specifier in the parameter-declaration-clause, in
   order of appearance" (its scope: Context::template_parameter_scope) */
Checked DeclarationRules::invented_parameters(
    const ScratchFrame<PlaceholderParameter> &placeholders,
    ScratchFrame<TemplateParameter> *parameters)
{
    uint32_t first = parameters->size();
    for (PlaceholderParameter one : placeholders) {
        if (!one.placeholder.is_token() &&
            syntax::is_decltype_auto(PlaceholderTypeSpecifier(one.placeholder)))
            return context.ill_formed(one.placeholder, "dcl.spec.auto",
                                      "'decltype(auto)' not allowed in "
                                      "function prototype");
        TemplateParameterPosition position =
            next_template_position(context.scope(), *parameters);
        position.pack = one.pack;
        parameters->append({.kind = TemplateParameterKind::Type,
                            .name = none_value,
                            .where = context.location(one.placeholder),
                            .position = position,
                            .invented = true,
                            .pack = one.pack,
                            .default_argument = none_value});
    }
    if (parameters->size() > first)
        invented = (*parameters)[first].position;
    return done;
}

/* [temp.constr.decl]/3: after the template-head's, "the
   constraint-expression introduced by each type-constraint in the
   parameter-declaration-clause of a function declaration" */
Checked DeclarationRules::invented_constraints(
    const ScratchFrame<PlaceholderParameter> &placeholders,
    ScratchFrame<TemplateParameter> &parameters,
    TemplateConstraints &constraints)
{
    uint32_t i = parameters.size() - placeholders.size();
    for (PlaceholderParameter one : placeholders) {
        uint32_t at = i++;
        if (one.placeholder.is_token())
            continue;
        TypeConstraint written =
            PlaceholderTypeSpecifier(one.placeholder).type_constraint();
        if (!written)
            continue;
        if (Checked checked =
                parameter_constraint(written, at, parameters, constraints);
            !checked)
            return checked.failure();
    }
    return done;
}

} // namespace cplusplus::sema2

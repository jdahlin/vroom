/*
 * deduction-guide.cpp: [temp.deduct.guide] Deduction guides: the
 * declaration of one, a function (or a function template) that no name
 * lookup finds, recorded with the class template it deduces the arguments
 * of.
 *
 *     deduction-guide:
 *         explicit-specifier_opt template-name '(' parameter-declaration-clause ')' '->' simple-template-id ';'
 */
#include "../basic/name-lookup.h"
#include "../class/deferred-members.h"
#include "../declaration/declarations.h"
#include "constraint-expressions.h"
#include "template-arguments.h"
#include "template-declaration.h"
#include "templates.h"

namespace cplusplus::sema2
{

/* [temp.param]/14: "A template parameter of a deduction guide template
   ([temp.deduct.guide]) that does not have a default argument shall be
   deducible from the parameter-type-list of the deduction guide template."
   (a pack may be empty) */
static bool all_deducible(Context &context, Function guide,
                          const ScratchFrame<TemplateParameter> &parameters,
                          SyntaxElement at)
{
    OwnedArray<bool> used;
    for (TemplateParameter one : parameters)
        used.append(one.default_argument || one.pack);
    for (Parameter parameter : guide.parameters())
        TemplateRules::deducible(context, parameter.type,
                                 parameters[0].position.depth, used);
    bool all = true;
    for (bool one : used)
        all = all && one;
    if (all)
        return true;
    context.ill_formed(at, "temp.param",
                       "deduction guide template contains a template "
                       "parameter that cannot be deduced");
    for (uint32_t i = 0; i < used.size(); i++)
        if (!used[i] && parameters[i].name)
            context.note(parameters[i].where,
                         "non-deducible template parameter '{}'",
                         *parameters[i].name);
    return false;
}

void TemplateDeclarationRules::deduction_guide(
    DeductionGuide written, const ScratchFrame<TemplateParameter> &parameters,
    const TemplateConstraints &constraints)
{
    syntax::DeductionGuideParts parts = syntax::deduction_guide_parts(written);
    Name name = context.name(parts.name);
    bool templated = !parameters.empty();
    Scope region = context.scope();
    if (templated)
        region = *region.enclosing();
    /* /3: "A deduction-guide shall be declared in the same scope as the
       corresponding class template and, for a member class template, with
       the same access." */
    Optional<Template> of;
    if (auto found = region.find(name))
        of = found->as_template();
    if (!of || of->templated() != DeclarationKind::Class) {
        auto elsewhere = NameLookup(context).unqualified(name, parts.name);
        if (!elsewhere)
            return;
        Optional<Declaration> found = elsewhere->first();
        if (!found || !found->as_template() ||
            found->as_template()->templated() != DeclarationKind::Class) {
            context.ill_formed(parts.name, "temp.deduct.guide",
                               "a deduction guide of no class template");
            return;
        }
        context.ill_formed(parts.name, "temp.deduct.guide",
                           "deduction guide must be declared in the same "
                           "scope as template '{}'",
                           *found);
        context.note(found->where(), "template is declared here");
        return;
    }
    /* /3: "The template-name shall be the same identifier as the
       template-name of the simple-template-id." */
    if (!(context.name(parts.id.template_id().name()) == name)) {
        context.ill_formed(parts.id, "temp.deduct.guide",
                           "deduced type of deduction guide is not written "
                           "as a specialization of template '{}'",
                           Declaration(*of));
        return;
    }
    /* /3 (the enclosing class is being defined) */
    if (region.owner() && region.owner()->as_class() &&
        context.specified_access &&
        !(*context.specified_access == Declaration(*of).member_access())) {
        context.ill_formed(parts.name, "temp.deduct.guide",
                           "deduction guide has different access from the "
                           "corresponding member template");
        context.note(of->where(), "template is declared here");
        return;
    }
    /* [ext:clang_deduction_guide_attributes]: those that change nothing;
       another is refused, taken by nothing */
    if (parts.attributes &&
        !attributes(context, parts.attributes, AttributeSubject::Function)) {
        return;
    }
    DeclSpecifiers specifiers;
    if (parts.explicit_.is_node()) {
        if (!rules.explicit_specifier(ExplicitSpecifier(parts.explicit_),
                                      specifiers))
            return;
    } else {
        specifiers.explicit_ = parts.explicit_;
    }
    auto list = rules.parameters_and_qualifiers(parts.parameters, false,
                                                {.deferred = place.deferred});
    if (!list)
        return;
    /* [ext:clang_later_edition_features] CWG2707 */
    TemplateConstraints constrained = constraints;
    if (parts.requires_clause) {
        DeclaratorScope in(
            context,
            context.parameter_list(*list).declarator_scope().value_or(
                context.scope()),
            none_value);
        auto trailing = ConstraintRules(rules).clause_expression(
            syntax::requires_clause_expression(parts.requires_clause));
        if (!trailing ||
            !ConstraintRules(rules).conjoin(constrained, *trailing)) {
            context.drop_parameters(*list);
            return;
        }
        constrained.trailing = *trailing;
    }
    Analysed<Type> returns = [&] {
        DeclaratorScope in(
            context,
            context.parameter_list(*list).declarator_scope().value_or(
                context.scope()),
            none_value);
        return TemplateArgumentRules(rules).template_id_type(parts.id, *of);
    }();
    if (!returns) {
        context.drop_parameters(*list);
        return;
    }
    Function guide = context.declare_hidden_function(
        region, context.location(parts.name), name, *returns, *list,
        ConstexprKind::None);
    rules.declared_explicit(guide, specifiers);
    /* [class.mem]/6 */
    if (place.deferred)
        place.deferred->declared(guide, *list, context.scope());
    if (!templated) {
        for (uint32_t i = context.last_guide(*of); i;) {
            Context::Guide earlier = context.guides[i - 1];
            i = earlier.earlier;
            auto other = context.declaration(earlier.declared).as_function();
            if (!other || !(other->parameters() == guide.parameters()))
                continue;
            context.ill_formed(parts.name, "temp.deduct.guide",
                               "redeclaration of deduction guide");
            context.note(other->where(), "previous declaration is here");
            return;
        }
        context.add_guide(*of, guide, GuideKind::Written);
        return;
    }
    if (!all_deducible(context, guide, parameters, parts.name))
        return;
    Template declared = context.declare_hidden_template(
        region, context.location(parts.name), name, DeclarationKind::Function,
        parameters);
    context.set_obligations(declared);
    declared.set_pattern(context, guide);
    declared.constrain(context, constrained);
    /* /3: "Two deduction guide declarations in the same translation unit for
       the same class template shall not have equivalent
       parameter-declaration-clauses." */
    for (uint32_t i = context.last_guide(*of); i;) {
        Context::Guide earlier = context.guides[i - 1];
        i = earlier.earlier;
        auto other = context.declaration(earlier.declared).as_template();
        if (earlier.kind != GuideKind::Written || !other ||
            TemplateRules(context).equivalent(*other, declared) !=
                Equivalence::Same)
            continue;
        context.ill_formed(parts.name, "temp.deduct.guide",
                           "redeclaration of deduction guide");
        context.note(other->where(), "previous declaration is here");
        return;
    }
    context.add_guide(*of, declared, GuideKind::Written);
}

} // namespace cplusplus::sema2

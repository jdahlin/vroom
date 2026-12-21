/*
 * concept-definition.cpp: [temp.concept] a concept's declaration, and
 * [temp.param]/4 the type-constraint that names one.
 *
 *     concept-definition:
 *         concept concept-name = constraint-expression ;
 *
 * Their satisfaction is rules/template/constraints.cpp's.
 */
#include "templates.h"
#include "../declaration/declarations.h"
#include "../expression/expressions.h"
#include "../../context/expression-nodes.h"
#include "../../syntax/syntax.h"
#include "../../context/specializations.h"
#include "../basic/name-lookup.h"
#include "../basic/qualified-lookup.h"

namespace cplusplus::sema2
{

/* [temp.concept]/2: its pattern a bool variable */
void DeclarationRules::concept_definition(
    ConceptDefinition written,
    const ScratchFrame<TemplateParameter> &parameters)
{
    SyntaxElement name = syntax::concept_name(written);
    /* [temp.concept]/4: "A concept shall not have associated constraints." */
    if (context.head_constraint.joined) {
        context.ill_formed(name, "temp.concept",
                           "concept cannot have associated constraints");
        return;
    }
    /* [temp.concept]/2: "A concept-definition declares a concept." */
    auto constraint = ExpressionRules(context).expression(
        syntax::concept_constraint(written));
    if (!constraint)
        return;
    /* (an invalid one is still a concept, of no pattern: each concept-id
       of it fails without another error) */
    Checked valid = atomic_constraints_bool(context, *constraint);
    auto declared =
        template_named(name, DeclarationKind::Variable, parameters, true);
    if (!declared)
        return;
    declared->mark_concept(context);
    if (!valid)
        return;
    Variable pattern = context.declare_hidden_variable(
        context.scope(), context.location(name), context.name(name),
        Type::fundamental(FundamentalType::Bool),
        {.duration = StorageDuration::Static,
         .constexpr_ = true,
         .internal = false,
         .defined = true,
         .inline_ = true});
    context.initialize_variable(pattern, *constraint);
    declared->set_pattern(context, pattern);
}

/* [temp.param]/4: "If Q is of the form C<A_1, ..., A_n>, then let E' be
   C<T, A_1, ..., A_n>.  Otherwise, let E' be C<T>." */
Analysed<Expression> DeclarationRules::type_constraint(TypeConstraint written,
                                                       Type constrained)
{
    TypeConstraintNamed named = written.named();
    SyntaxElement id = named.concept_name();
    Name name = context.name(id);
    /* [basic.lookup.qual]: of a nested-name-specifier, in what it
       nominates */
    Optional<LookupResult> found;
    WrittenQualifier written_qualifier;
    if (SyntaxElement nested = named.nested_name_specifier()) {
        ScratchFrame<SyntaxElement> names(context.scratch);
        syntax::NestedNameParts parts =
            syntax::nested_name_components(SyntaxRef(nested), &names);
        written_qualifier = {.levels = static_cast<uint8_t>(names.size()),
                             .global = parts.global};
        auto region = qualifier(context, NestedNameSpecifier(nested));
        if (!region)
            return region.failure();
        if (region->dependent)
            return context.not_yet(written, "temp.param",
                                   "a type-constraint of a dependent "
                                   "nested-name-specifier");
        auto looked_up =
            QualifiedNameRules(context).lookup(*region->region, name, id);
        if (!looked_up)
            return looked_up.failure();
        if (looked_up->empty())
            return not_found_in(context, id, *region->region, "member");
        found = *looked_up;
    } else {
        auto looked_up = NameLookup(context).unqualified(name, id);
        if (!looked_up)
            return looked_up.failure();
        found = *looked_up;
    }
    Optional<Template> concept_;
    if (auto first = found->first())
        concept_ = first->as_template();
    if (!concept_ || !concept_->is_concept())
        return context.ill_formed(id, "temp.param",
                                  "'{}' does not name a concept", name);
    ScratchFrame<SyntaxElement> items(context.scratch);
    if (SyntaxElement list = named.arguments())
        template_argument_items(list, &items);
    ScratchFrame<TemplateArgument> given(context.scratch);
    given.append(TemplateArgument::of_type(constrained));
    if (Checked checked =
            template_arguments(*concept_, items, written, &given, false, 1);
        !checked)
        return checked.failure();
    return new (context) VariableTemplateIdNode(
        written, Type::fundamental(FundamentalType::Bool),
        Specializations(context).written(*concept_, given.span()),
        ValueCategory::Prvalue, written_qualifier);
}

} // namespace cplusplus::sema2

/*
 * abbreviated-template.cpp: [dcl.fct]/18, [dcl.spec.auto]/2 the template
 * parameters that the placeholders among a parameter-declaration-clause's
 * decl-specifiers invent, of a generic lambda ([expr.prim.lambda.closure]/3)
 * or of an abbreviated function template: added after the ones written in
 * a template-head, with the constraints their type-constraints introduce.
 */
#include "../basic/qualified-lookup.h"
#include "constraint-expressions.h"
#include "specializations.h"
#include "template-declaration.h"
#include "template-parameters.h"
#include "templates.h"
#include "../declaration/declarations.h"
#include "../../syntax/lambda-expression.h"
#include <array>

namespace cplusplus::sema2
{

/* the parameter-declarations of a clause that have a placeholder */
struct PlaceholderList {
    ScratchFrame<PlaceholderParameter> *found{};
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

void TemplateParameterRules::placeholder_parameters(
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
Checked TemplateParameterRules::invented_parameters(
    const ScratchFrame<PlaceholderParameter> &placeholders,
    ScratchFrame<TemplateParameter> *parameters)
{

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

    return done;
}

/* [temp.constr.decl]/3: after the template-head's, "the
   constraint-expression introduced by each type-constraint in the
   parameter-declaration-clause of a function declaration" */
Checked TemplateParameterRules::invented_constraints(
    const ScratchFrame<PlaceholderParameter> &placeholders,
    ScratchFrame<TemplateParameter> &parameters,
    TemplateConstraints &constraints)
{
    /* (each part's errors are its own) */
    Failures failed;
    uint32_t i = parameters.size() - placeholders.size();
    for (PlaceholderParameter one : placeholders) {
        uint32_t at = i++;
        if (one.placeholder.is_token())
            continue;
        TypeConstraint written =
            PlaceholderTypeSpecifier(one.placeholder).type_constraint();
        if (!written)
            continue;
        if (Checked checked = ConstraintRules(rules).parameter_constraint(
                written, at, parameters, constraints);
            !checked) {
            failed.add(checked.failure());
            continue;
        }
    }
    if (failed)
        return failed.failed();
    return done;
}

/* the declarators of `declaration`, a function-definition or a namespace's
   or class's simple-declaration (none of another declaration) */
static void declarators_of(SyntaxElement declaration,
                           ScratchFrame<SyntaxElement> *out)
{
    if (!declaration)
        return;
    if (syntax::FunctionDefinition::accepts(declaration.kind())) {
        out->append(syntax::function_declarator(
            syntax::FunctionDefinition(declaration)));
    } else if (syntax::SimpleDeclaration::accepts(declaration.kind())) {
        if (SyntaxElement list = syntax::init_declarator_list(
                syntax::SimpleDeclaration(declaration)))
            syntax::init_declarators(list, out);
        for (uint32_t i = 0; i < out->size(); i++)
            out->set(i, syntax::init_declarator_parts((*out)[i]).declarator);
    } else if (syntax::MemberSimpleDeclaration::accepts(declaration.kind())) {
        syntax::member_declarators(syntax::MemberSimpleDeclaration(declaration),
                                   out);
        for (uint32_t i = 0; i < out->size(); i++) {
            SyntaxElement one = (*out)[i];
            if (!one.is_token() &&
                MemberDeclaratorWithParts::accepts(one.kind()))
                out->set(i, syntax::member_declarator_parts(
                                MemberDeclaratorWithParts(one))
                                .declarator);
        }
    }
}

/* the parameters-and-qualifiers with a placeholder of the function that
   `declaration`, a templated one or one without a template-head, declares
   ({}: without one) */
Analysed<SyntaxElement>
TemplateDeclarationRules::abbreviated_clause(SyntaxElement declaration)
{
    if (!declaration.has(SyntaxFact::PlaceholderParameter))
        return SyntaxElement{};
    ScratchFrame<SyntaxElement> declarators(context.scratch);
    declarators_of(declaration, &declarators);
    SyntaxElement found;
    for (SyntaxElement declarator : declarators) {
        syntax::ParametersAndQualifiers clause =
            syntax::declared_parameters(declarator);
        if (!clause.has(SyntaxFact::PlaceholderParameter))
            continue;
        ScratchFrame<PlaceholderParameter> own(context.scratch);
        TemplateParameterRules(rules).placeholder_parameters(SyntaxRef(clause),
                                                             &own);
        if (own.empty())
            continue;
        if (declarators.size() > 1) {
            return context.not_yet(own[0].placeholder, "dcl.fct",
                                   "an abbreviated function template beside "
                                   "another declarator");
        }
        found = clause;
    }
    return found;
}

NestedNameSpecifier declared_qualifier(Context &context,
                                       SyntaxElement declaration)
{
    /* (of several template-heads) */
    while (declaration &&
           syntax::TemplateDeclaration::accepts(declaration.kind()))
        declaration = syntax::templated_declaration(
            syntax::TemplateDeclaration(declaration));
    if (!declaration)
        return {};
    ScratchFrame<SyntaxElement> declarators(context.scratch);
    declarators_of(declaration, &declarators);
    if (!declarators.empty()) {
        QualifiedId id = syntax::qualified_declarator_id(declarators[0]);
        if (!id)
            return {};
        return id.nested_name_specifier();
    }
    if (OpaqueEnumDeclaration::accepts(declaration.kind()))
        return syntax::declared_type_qualifier(declaration);
    if (!SimpleDeclaration::accepts(declaration.kind()))
        return {};
    for (SyntaxElement specifier : syntax::decl_specifiers(
             SimpleDeclaration(declaration).decl_specifier_seq()))
        if (specifier.is_node())
            if (auto found = syntax::declared_type_qualifier(specifier))
                return found;
    return {};
}

/* [temp.pre]/6: "A template, a template explicit specialization, or a class
   template partial specialization shall not have C linkage": `declaration`,
   with the template-heads `heads`, is one there and no member of a class
   template ([dcl.link]/5: a class's members have C++ linkage) */
Checked TemplateDeclarationRules::no_c_linkage(
    syntax::TemplateDeclaration written, SyntaxElement declaration,
    const ScratchFrame<TemplateParameter> &parameters)
{
    Optional<Declaration> owner = context.scope().owner();
    if (!context.c_linkage() || (owner && owner->as_class()) ||
        written.concept_definition() || !declaration ||
        syntax::TemplateDeclaration::accepts(declaration.kind()) ||
        ExplicitSpecialization::accepts(declaration.kind()))
        return done;
    auto of_classes = heads_of_classes(declaration, parameters);
    if (!of_classes)
        return of_classes.failure();
    if (*of_classes)
        return done;
    return context.ill_formed(written, "temp.pre",
                              "templates must have C++ linkage");
}

Analysed<bool> TemplateDeclarationRules::heads_of_classes(
    SyntaxElement declaration,
    const ScratchFrame<TemplateParameter> &parameters)
{
    NestedNameSpecifier qualifier = declared_qualifier(context, declaration);
    if (!qualifier)
        return false;
    TemplateConstraints none;
    TemplateHeads own{
        .outer = place.heads, .parameters = parameters, .constraints = none};
    TemplateDeclarationRules inside(rules, {.heads = own});
    EnteredScope in_parameters(context,
                               context.template_parameter_scope(parameters));
    Restore<Optional<Declaration>> member(context.nesting.member_defined,
                                          context.nesting.member_defined);
    auto region = inside.member_region(qualifier);
    if (!region)
        return region.failure();
    uint32_t written = 1;
    for (auto head = place.heads; head; head = head->outer)
        written++;
    return written <= TemplateRules::heads_around(region->members());
}

/* [temp.mem]/1: a template-declaration of several template-heads, the first
   `outer`'s, that declares no member: reported */
bool TemplateDeclarationRules::extraneous_head(
    syntax::TemplateDeclaration outer)
{
    syntax::TemplateDeclaration written = outer;
    for (SyntaxElement inner = syntax::templated_declaration(written);
         inner && syntax::TemplateDeclaration::accepts(inner.kind());
         inner = syntax::templated_declaration(written))
        written = syntax::TemplateDeclaration(inner);
    if (ConceptDefinition concept_ = written.concept_definition()) {
        context.ill_formed(syntax::concept_name(concept_), "temp.concept",
                           "extraneous template parameter list in concept "
                           "definition");
        return true;
    }
    SyntaxElement declared = syntax::templated_declaration(written);
    if (!declared)
        return false;
    if (AliasDeclaration::accepts(declared.kind())) {
        context.ill_formed(declared, "temp.mem",
                           "extraneous template parameter list in alias "
                           "template declaration");
        return true;
    }
    ScratchFrame<SyntaxElement> declarators(context.scratch);
    declarators_of(declared, &declarators);
    if (!declarators.empty()) {
        if (syntax::qualified_declarator_id(declarators[0]))
            return false;
    } else {
        if (!SimpleDeclaration::accepts(declared.kind()))
            return false;
        syntax::DeclSpecifierSeq specifiers =
            SimpleDeclaration(declared).decl_specifier_seq();
        /* [temp.mem.enum]/1: a member template class's enumeration */
        if (auto e = syntax::enum_specifier_of(specifiers);
            e && syntax::enum_head_parts(*e).qualified)
            return false;
        auto only = sole_class_specifier(specifiers);
        if (!only || !*only || only->is_token() ||
            syntax::names_class_qualified(*only))
            return false;
    }
    (void)extraneous_member_head(outer);
    return true;
}

TemplateDeclarationRules::AbbreviatedTemplate
TemplateDeclarationRules::abbreviated_template(SyntaxElement declaration)
{
    auto clause = abbreviated_clause(declaration);
    if (!clause)
        return {.declared = true, .body = none_value};
    if (!*clause)
        return {.declared = false, .body = none_value};
    /* [temp.pre]/6 */
    Optional<Declaration> owner = context.scope().owner();
    if (context.c_linkage() && !(owner && owner->as_class())) {
        context.ill_formed(declaration, "temp.pre",
                           "templates must have C++ linkage");
        return {.declared = true, .body = none_value};
    }
    ScratchFrame<PlaceholderParameter> placeholders(context.scratch);
    TemplateParameterRules(rules).placeholder_parameters(SyntaxRef(*clause),
                                                         &placeholders);
    return {.declared = true,
            .body = abbreviated_template(declaration, *clause, placeholders)};
}

Optional<MemberFunctionBody> TemplateDeclarationRules::abbreviated_template(
    SyntaxElement declaration, SyntaxElement clause,
    const ScratchFrame<PlaceholderParameter> &placeholders)
{
    Restore<bool> collecting(context.collecting_obligations, true);
    context.obligations.clear();
    ScratchFrame<TemplateParameter> parameters(context.scratch);
    if (!TemplateParameterRules(rules).invented_parameters(placeholders,
                                                           &parameters))
        return none_value;
    EnteredScope in_parameters(context,
                               context.template_parameter_scope(parameters));
    TemplateConstraints constraints;
    AbbreviatedHead invents{.clause = clause,
                            .placeholders = placeholders,
                            .parameters = parameters};
    DeclarationPlace inside = place;
    inside.abbreviated = invents;
    Optional<Declaration> owner = context.scope().enclosing()->owner();
    if (owner && owner->as_class())
        return TemplateDeclarationRules(rules, inside)
            .templated_member(declaration, parameters, constraints);
    TemplateHeads own{.outer = place.heads,
                      .parameters = parameters,
                      .constraints = constraints};
    inside.heads = own;
    TemplateDeclarationRules(rules, inside)
        .templated_declaration(declaration, parameters, constraints);
    return none_value;
}

/* [temp.expl.spec]/16: `declared`, an abbreviated function template, is a member template of
   a class template's specialization, a 'template<>' for each of those
   classes and none for its own */
Checked
SpecializationRules::abbreviated_specialization(ExplicitSpecialization written,
                                                SyntaxElement declared)
{
    ScratchFrame<SyntaxElement> declarators(context.scratch);
    declarators_of(declared, &declarators);
    auto target = specialized_in(declarators[0]);
    if (!target)
        return target.failure();
    uint32_t needed = 0;
    for (Optional<Scope> around = *target;
         around && around->kind() == ScopeKind::Class;) {
        Class c = *around->owner()->as_class();
        if (c.explicitly() == Explicitly::Specialized)
            break;
        if (c.specialization())
            needed++;
        around = c.scope().outside_template_parameters();
    }
    if (place.specialization_heads > needed)
        return context.ill_formed(written, "temp.expl.spec",
                                  "extraneous template parameter list in "
                                  "template specialization");
    ScratchFrame<TemplateParameter> none(context.scratch);
    EnteredScope specialized(context, context.template_parameter_scope(
                                          none, static_cast<uint16_t>(needed)));
    DeclarationPlace member = place;
    member.specializes_member_template = true;
    uint32_t errors = context.errors();
    (void)TemplateDeclarationRules(rules, member)
        .abbreviated_template(declared);
    if (context.errors() != errors)
        return Failed{Failure::Diagnosed};
    return done;
}

} // namespace cplusplus::sema2

/*
 * member-definition.cpp: [temp.mem.func], [temp.mem.class], [temp.static],
 * [temp.mem]: the members of class templates, and member templates, defined
 * outside their classes: which class the declarator-id's or
 * class-head-name's nested-name-specifier names, and which template-heads
 * are the enclosing templates' and which the member's own.
 */
#include <algorithm>
#include "../basic/qualified-lookup.h"
#include "../declaration/declarations.h"
#include "../../context/specializations.h"
#include "specializations.h"
#include "template-declaration.h"
#include "templates.h"

namespace cplusplus::sema2
{

/* [temp.over.link]/6: `of`, one of several templates with the arguments of a
   member's declarator-id, has the constraints of the template-head of its
   depth */
bool TemplateRules::constrained_as_written(Template of)
{
    uint16_t of_depth = of.depth();
    for (auto head = context.nesting.member_heads; head; head = head->outer)
        if (!head->parameters.empty() &&
            head->parameters[0].position.depth == of_depth)
            return equivalent(of.constraints(), head->constraints) !=
                   Equivalence::Different;
    return true;
}

/* [temp.expl.spec]/16: whether `of` is a member template of a class
   template's implicit specialization, not specialized for it: its members
   are the class template's to define */
static bool undefined_member_template(Template of)
{
    return of.instantiated_from() &&
           of.pattern() == TemplateRules::origin(of).pattern();
}

/* [temp.mem.func]/1: "the template arguments ... in the template-name in
   the definition of the member ... shall be the template parameters", or
   those of a partial specialization ([temp.class.spec.mfunc]/1): the class
   of the template's definition that `named` is in a member's definition
   outside it (none: another dependent type) */
Optional<Class> TemplateRules::defined_class(Type named)
{
    auto written = named.as_dependent_specialization();
    if (!written)
        return none_value;
    Specialization s = context.specialization(*written);
    Template of = s.of();
    Optional<Declaration> pattern;
    ScratchFrame<TemplateArgument> arguments(context.scratch);
    for (TemplateArgument argument : s.arguments())
        arguments.append(argument);
    bool own =
        own_arguments(of.depth(), of.parameter_count(), arguments.span());
    if (own && constrained_as_written(of))
        pattern = of.pattern();
    for (Optional<Template> partial = origin(of).first_partial();
         partial && !pattern; partial = partial->next_partial())
        if (equivalent(*partial->partial_of(), named) == Equivalence::Same &&
            constrained_as_written(*partial))
            pattern = partial->pattern();
    /* (no head of these constraints: own_head says so) */
    if (own && !pattern)
        pattern = of.pattern();
    if (!pattern || undefined_member_template(of))
        return none_value;
    return pattern->as_class();
}

/* the class or namespace whose member a declaration outside it declares;
   context.nesting.member_defined is that class, for the caller to restore
   (its names' access is checked where the member is declared) */
Analysed<QualifiedRegion>
TemplateDeclarationRules::member_region(NestedNameSpecifier written)
{
    uint32_t kept = context.deferred_access.size();
    Restore<bool> deferring(context.defer_access, true);
    Restore<Optional<const TemplateHeads &>> defining(
        context.nesting.member_heads, place.heads);
    Restore<SyntaxElement> itself(context.nesting.member_qualifier, {});
    auto named = qualifier(context, written);
    context.deferred_access.resize(kept);
    if (!named)
        return named.failure();
    /* /1: the arguments of a template without partial specializations are
       its parameters */
    if (named->dependent)
        if (auto written_as = named->dependent->as_dependent_specialization()) {
            Template of = context.specialization(*written_as).of();
            if (undefined_member_template(of))
                return context.ill_formed(written, "temp.expl.spec",
                                          "out-of-line definition of a member "
                                          "of class '{}' without definition",
                                          *named->dependent);
            if (!TemplateRules::origin(of).first_partial()) {
                if (!of.pattern())
                    return context.ill_formed(written, "temp.mem.func",
                                              "a member defined outside a "
                                              "class template that has no "
                                              "definition");
                return context.ill_formed(written, "temp.mem.func",
                                          "nested name specifier '{}' does "
                                          "not refer into a class template or "
                                          "partial specialization",
                                          *named->dependent);
            }
        }
    if (named->dependent)
        return context.ill_formed(
            written, "temp.res",
            "nested name specifier '{}' for declaration does not refer into "
            "a class, class template or class template partial "
            "specialization",
            *named->dependent);
    if (auto owner = named->region->owner(); owner && owner->as_class())
        context.nesting.member_defined = owner;
    return *named->region;
}

Failures TemplateDeclarationRules::no_member_defaults(
    const ScratchFrame<TemplateParameter> &parameters)
{
    Failures defaulted;
    for (TemplateParameter parameter : parameters)
        if (parameter.default_argument)
            defaulted.add(context.ill_formed(
                parameter.where, "temp.param",
                "cannot add a default template argument to the definition of "
                "a member of a class template"));
    return defaulted;
}

/* [temp.mem]/1, [temp.expl.spec]/16: the template-heads with parameters that a
   definition outside `members` is written with for the classes around it: none
   for a specialization's class (`template<>`), whose member templates are as
   deep as its template's all the same */
uint32_t TemplateRules::heads_around(Scope members)
{
    uint32_t levels = members.template_levels();
    /* (a member template first declared in the specialization's own definition
       has its parameters around its class, as deep as they are written) */
    bool own = false;
    Optional<Declaration> around = members.owner();
    while (around && around->as_class()) {
        auto of = around->as_class()->specialization();
        if (of && !around->as_class()->is_pattern()) {
            if (own)
                return levels;
            return levels - std::min<uint32_t>(levels, of->of().depth() + 1);
        }
        Scope declared = around->scope();
        own = declared.is_template_parameters();
        if (own)
            declared = *declared.enclosing();
        around = declared.owner();
    }
    return levels;
}

/* [temp.mem]/1: "A member template that is defined outside of its class
   template definition shall be specified with the template-parameters of
   the class template followed by the template-parameters of the member
   template": whether the innermost template-head is the member's own; the
   others each the class template's ([temp.mem.func]/1) */
Analysed<bool> TemplateDeclarationRules::own_head(QualifiedRegion region,
                                                  SyntaxElement at)
{
    uint32_t levels = TemplateRules::heads_around(region.members());
    uint32_t written = 0;
    for (auto head = place.heads; head; head = head->outer)
        written++;
    if (written > levels + 1)
        return context.ill_formed(at, "temp.mem",
                                  "extraneous template parameter list in "
                                  "template specialization or out-of-line "
                                  "template definition");
    if (written < levels)
        return context.ill_formed(at, "temp.mem",
                                  "too few template parameter lists in the "
                                  "definition of a member of '{}'",
                                  *region.owner());
    if (place.heads && region.kind() == QualifiedRegion::Kind::Class) {
        if (Checked counted =
                SpecializationRules(rules, place)
                    .template_headers(region.members(), false, at);
            !counted)
            return counted.failure();
    }
    bool own = written > levels;
    auto head = place.heads;
    /* [temp.param]/12: "A default template-argument shall not be specified in
       the template-parameter-lists of the definition of a member of a class
       template that appears outside of the member's class." */
    if (own && levels) {
        Failures defaulted = no_member_defaults(head->parameters);
        if (defaulted)
            return defaulted.failed();
    }
    if (own)
        head = head->outer;
    Optional<Class> around;
    if (region.owner())
        around = region.owner()->as_class();
    for (; head && around;) {
        Declaration c = *around;
        if (c.scope().is_template_parameters()) {
            auto of = Specializations(context).template_of(*around);
            if (!of)
                return context.not_yet(at, "temp.mem.func",
                                       "a member of this class template "
                                       "defined outside it");
            Equivalence same = both(same_template_head(*of, head->parameters),
                                    TemplateRules(context).equivalent(
                                        of->constraints(), head->constraints));
            if (same == Equivalence::Unknown)
                return context.not_yet(at, "temp.over.link",
                                       "comparing these template-heads");
            if (same == Equivalence::Different)
                return context.ill_formed(at, "temp.mem.func",
                                          "the template parameters of a "
                                          "member's definition are not those "
                                          "of '{}'",
                                          c);
            /* [temp.param]/12 */
            Failures defaulted = no_member_defaults(head->parameters);
            if (defaulted)
                return defaulted.failed();
            head = head->outer;
        }
        Optional<Declaration> owner = c.scope().owner();
        if (c.scope().is_template_parameters())
            owner = c.scope().enclosing()->owner();
        around = none_value;
        if (owner)
            around = owner->as_class();
    }
    return own;
}

/* [temp.local]/9: "for each non-dependent base class ..., if the name of the
   base class or the name of a member of the base class is the same as the
   name of a template-parameter, the base class name or member name hides the
   template-parameter name" */
static bool in_a_base(Class c, Name name)
{
    return std::ranges::any_of(c.bases(), [&](BaseClass base) {
        return Declaration(base.base).name() == name ||
               base.base.members().find(name) || in_a_base(base.base, name);
    });
}

/* [temp.local]/8, /9: whether the class whose members are `target`, or one
   around it up to the class template of the template-head at `depth`,
   declares `name` */
static bool hidden_by_member(Scope target, Name name, uint16_t depth)
{
    for (Scope s = target; s.kind() == ScopeKind::Class;) {
        if (s.find(name) || in_a_base(*s.owner()->as_class(), name))
            return true;
        s = s.owner()->scope();
        if (!s.is_template_parameters())
            continue;
        if (s.template_levels() == depth + 1)
            return false;
        s = *s.enclosing();
    }
    return false;
}

/* the region of the template-heads' names in a member's definition outside
   its class, whose members are `target`: one within the class's, with the
   member's own parameters when it is a template (its scope's enclosing one
   is then the class's, as in the class).
   [temp.local]/8: "the name of a member of the class template hides the
   name of a template-parameter of any enclosing class templates (but not a
   template-parameter of the member if the member is a class or function
   template)" */
Scope TemplateDeclarationRules::head_scope(Scope target)
{
    ScratchFrame<TemplateParameter> visible(context.scratch);
    bool own = false;
    uint16_t levels = 0;
    for (auto head = place.heads; head; head = head->outer)
        levels++;
    own = levels > TemplateRules::heads_around(target);
    for (auto head = place.heads; head; head = head->outer) {
        for (TemplateParameter parameter : head->parameters) {
            if (!own && parameter.name &&
                hidden_by_member(target, *parameter.name,
                                 parameter.position.depth))
                parameter.name = none_value;
            for (TemplateParameter inner : visible)
                if (parameter.name && inner.name &&
                    *inner.name == *parameter.name)
                    parameter.name = none_value;
            visible.append(parameter);
        }
        own = false;
    }
    /* (a specialization's member template is as deep as the template's,
       its own head alone written after the `template<>`s) */
    for (TemplateParameter parameter : visible)
        levels = std::max(levels,
                          static_cast<uint16_t>(parameter.position.depth + 1));
    EnteredScope in_class(context, target);
    return context.template_parameter_scope(visible, levels, true);
}

} // namespace cplusplus::sema2

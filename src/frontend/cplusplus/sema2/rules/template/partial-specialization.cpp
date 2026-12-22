/*
 * sema2: [temp.class.spec] class template partial specializations: their
 * declarations, and which one a specialization is instantiated from
 * ([temp.class.spec.match], [temp.class.order]).
 *
 * A partial specialization is a template of its own ([temp.class.spec]/2)
 * that no lookup finds: its arguments are kept as the primary template's
 * template-id, dependent on its parameters.  It matches a specialization's
 * arguments when its parameters are deduced from them and substituting
 * them into that template-id gives the specialization again.
 */
#include "../basic/name-lookup.h"
#include "../declaration/declarations.h"
#include "templates.h"
#include "constraint-order.h"
#include "../overload/best-choice.h"
#include "../../context/specializations.h"

namespace cplusplus::sema2
{

/* (an array's elements in place: read before it grows) */
static CheckedSpan<const TemplateArgument>
arguments_of(const OwnedArray<TemplateArgument> &a)
{
    if (a.empty())
        return {};
    return {a.data(), a.size()};
}

/* [temp.deduct.type]/8: the parameters of `depth` that a type or template
   argument names in a deduced context, marked in `used` (a DependentName's
   qualifier is a non-deduced context, /5.1) */
static void deducible(const Context &context, const TemplateArgument &argument,
                      uint16_t depth, OwnedArray<bool> &used);

static void deducible(TemplateParameterPosition position, uint16_t depth,
                      OwnedArray<bool> &used)
{
    if (position.depth == depth && position.index < used.size())
        used[position.index] = true;
}

static void deducible(const Context &context, Type type, uint16_t depth,
                      OwnedArray<bool> &used)
{
    if (auto pattern = type.as_pack_expansion()) {
        deducible(context, *pattern, depth, used);
        return;
    }
    if (auto function = type.as_function_type()) {
        deducible(context, function->return_type(), depth, used);
        for (Type parameter : function->parameter_types())
            deducible(context, parameter, depth, used);
        return;
    }
    if (auto array = type.as_array()) {
        deducible(context, array->element(), depth, used);
        if (!array->has_dependent_bound())
            return;
        Expression bound = context.expression(array->dependent_bound());
        if (bound.kind() == ExpressionKind::TemplateParameterValue)
            deducible(bound.template_parameter(), depth, used);
        return;
    }
    if (auto position = type.as_template_parameter()) {
        deducible(*position, depth, used);
        return;
    }
    if (auto pointer = type.as_pointer()) {
        deducible(context, pointer->pointee(), depth, used);
        return;
    }
    if (auto reference = type.as_reference()) {
        deducible(context, reference->referred(), depth, used);
        return;
    }
    if (auto written = type.as_dependent_specialization()) {
        Specialization s = context.specialization(*written);
        if (auto position = s.of().parameter_position())
            deducible(*position, depth, used);
        for (TemplateArgument argument : s.arguments())
            deducible(context, argument, depth, used);
    }
}

static void deducible(const Context &context, const TemplateArgument &argument,
                      uint16_t depth, OwnedArray<bool> &used)
{
    switch (argument.kind) {
    case TemplateArgumentKind::Type:
        deducible(context, context.bound_type(argument.type), depth, used);
        return;
    case TemplateArgumentKind::Value:
        return;
    case TemplateArgumentKind::Expression: {
        /* ([temp.deduct.type]/13: the parameter's own type too) */
        Expression e = context.expression(*argument.dependent);
        if (e.kind() != ExpressionKind::TemplateParameterValue)
            return;
        deducible(e.template_parameter(), depth, used);
        deducible(context, e.type(), depth, used);
        return;
    }
    case TemplateArgumentKind::Template:
        if (auto position =
                context.named_template(argument).parameter_position())
            deducible(*position, depth, used);
        return;
    case TemplateArgumentKind::Pack:
        for (TemplateArgument element : context.elements(argument).arguments())
            deducible(context, element, depth, used);
        return;
    }
}

/*
 * [temp.class.spec]/1: "A template declaration in which the class
 * template name is a simple-template-id is a partial specialization of
 * the class template named in the simple-template-id"; its definition is
 * the class its instantiations are made from.
 */
Checked DeclarationRules::partial_class_specialization(
    syntax::ClassSpecifier written, SimpleTemplateId id,
    const ScratchFrame<TemplateParameter> &parameters,
    const TemplateConstraints &constraints)
{
    SyntaxElement name_written = id.template_id().name();
    Name name = context.name(name_written);
    auto found = NameLookup(context).unqualified(name, name_written);
    if (!found)
        return found.failure();
    Optional<Template> of;
    for (Declaration d : *found)
        if (!of)
            of = d.as_template();
    if (!of || of->templated() != DeclarationKind::Class)
        return context.ill_formed(name_written, "temp.names",
                                  "'{}' is not a class template", name);
    auto key = class_key(syntax::class_key(written.class_head()));
    if (!key)
        return context.not_yet(written, "class.pre", "this class-head");
    /* [temp.class.spec]/9: "The template parameter list of a
       specialization shall not contain default template argument
       values." */
    for (TemplateParameter parameter : parameters) {
        if (parameter.default_argument)
            return context.ill_formed(*parameter.default_argument,
                                      "temp.class.spec",
                                      "default template argument in a "
                                      "class template partial "
                                      "specialization");
    }
    ScratchFrame<SyntaxElement> items(context.scratch);
    template_argument_items(id.template_id().arguments(), &items);
    ScratchFrame<TemplateArgument> arguments(context.scratch);
    {
        Restore<bool> collecting(context.collecting_obligations, true);
        context.obligations.clear();
        if (Checked checked = template_arguments(*of, items, id, &arguments);
            !checked)
            return checked.failure();
    }
    /* [temp.class.spec]/8.3 (C++20's /9 bullet 3 as clang words it): the
       primary template's own arguments in order specialize nothing */
    uint16_t depth = 0;
    if (!parameters.empty())
        depth = parameters[0].position.depth;
    /* (a constrained one is more specialized by its constraints) */
    if (parameters.size() == of->parameter_count() && !constraints.joined &&
        TemplateRules(context).own_arguments(depth, parameters.size(),
                                             arguments.span()))
        return context.ill_formed(id, "temp.class.spec",
                                  "class template partial specialization "
                                  "does not specialize any template "
                                  "argument; to define the primary "
                                  "template, remove the template argument "
                                  "list");
    Type specialized = Specializations(context).written(*of, arguments.span());
    /* [temp.class.spec.match]/3: "If the template arguments of a partial
       specialization cannot be deduced because of the structure of its
       template-parameter-list and the template-id, the program is
       ill-formed" */
    OwnedArray<bool> used;
    for (uint32_t i = 0; i < parameters.size(); i++)
        used.append(false);
    deducible(context, specialized, depth, used);
    bool any = false;
    for (bool named : used)
        any = any || named;
    if (!any)
        return context.ill_formed(name_written, "temp.class.spec.match",
                                  "partial specialization of '{}' does not "
                                  "use any of its template parameters",
                                  name);
    for (uint32_t i = 0; i < used.size(); i++) {
        if (used[i])
            continue;
        Failed failed = context.ill_formed(
            id, "temp.class.spec.match",
            "class template partial specialization contains a template "
            "parameter that cannot be deduced; this partial specialization "
            "will never be used");
        if (parameters[i].name)
            context.note(parameters[i].where,
                         "non-deducible template parameter '{}'",
                         *parameters[i].name);
        return failed;
    }
    /* [basic.def.odr]/1: one definition of each partial specialization
       (its template-id the same: its parameters are named by position) */
    for (Optional<Template> earlier = of->first_partial(); earlier;
         earlier = earlier->next_partial())
        if (*earlier->partial_of() == specialized) {
            /* ([temp.over.link]/6: other constraints, another template) */
            Equivalence same = TemplateRules(context).equivalent(
                earlier->constraints(), constraints);
            if (same == Equivalence::Different)
                continue;
            if (same == Equivalence::Unknown)
                return context.not_yet(id, "temp.over.link",
                                       "comparing these constraints");
            Failed failed = context.ill_formed(
                id, "basic.def.odr", "redefinition of '{}'", specialized);
            context.note(earlier->where(), "previous definition is here");
            return failed;
        }
    Template partial = context.declare_partial_specialization(
        *of, context.location(id), specialized, parameters);
    /* [temp.constr.decl]/3: its own template-head's constraints, which a
       match satisfies ([temp.class.spec.match]/2) */
    partial.constrain(context, constraints);
    context.set_obligations(partial);
    /* [temp.class.spec]/2: a distinct template, defined by the
       class-specifier, in the parameters' region */
    Class pattern = context.declare_hidden_class(
        context.scope(), context.location(id), name, *key);
    partial.set_pattern(context, pattern);
    auto defined = class_body(written, pattern);
    if (!defined)
        return defined.failure();
    return done;
}

bool TemplateRules::names_undeduced(Type p,
                                    const ScratchFrame<Deduced> &deduced) const
{
    OwnedArray<bool> used;
    for (uint32_t i = 0; i < deduced.size(); i++)
        used.append(false);
    deducible(context, p, depth, used);
    bool undeduced = false;
    for (uint32_t i = 0; i < used.size(); i++) {
        /* (a specified pack may be extended, [temp.arg.explicit]/9) */
        bool known = deduced[i].explicit_ &&
                     deduced[i].argument.kind != TemplateArgumentKind::Pack;
        undeduced = undeduced || (used[i] && !known);
    }
    return undeduced;
}

/*
 * [temp.class.spec.match]/2: "A partial specialization matches a given
 * actual template argument list if the template arguments of the partial
 * specialization can be deduced from the actual template argument list";
 * deduced, they are substituted into its template-id, which must then be
 * `target` ([temp.deduct.type]/1: "make P ... compatible with A").  The
 * deduced arguments in `deduced` (false: no match).
 */
Analysed<bool> TemplateRules::partial_matches(
    Template of, Template partial, CheckedSpan<const TemplateArgument> actual,
    Type target, OwnedArray<TemplateArgument> &deduced)
{
    Type written = *partial.partial_of();
    Specialization pattern =
        context.specialization(*written.as_dependent_specialization());
    Restore<uint16_t> of_partial(depth, partial.depth());
    ScratchFrame<Deduced> found(context.scratch);
    for (uint32_t i = 0; i < partial.parameter_count(); i++)
        found.append({});
    /* (a list one of whose expansions stands where the primary has no
       pack is matched as written) */
    bool as_written = true;
    for (TemplateArgument p : pattern.arguments())
        as_written = as_written && !p.expansion;
    OwnedArray<TemplateArgument> ps;
    OwnedArray<TemplateArgument> given;
    for (TemplateArgument p : pattern.arguments())
        if (as_written || p.kind != TemplateArgumentKind::Pack)
            ps.append(p);
    if (!as_written) {
        ps.clear();
        flatten(pattern, ps);
    }
    for (TemplateArgument a : actual) {
        if (as_written || a.kind != TemplateArgumentKind::Pack)
            given.append(a);
        else
            flatten(context.elements(a), given);
    }
    Restore<bool> partials(matching_partial, true);
    if (!deduce_list(arguments_of(ps), arguments_of(given), found))
        return false;
    /* [temp.class.spec.match]/3: a parameter left undeduced matches
       nothing (ill-formed when no list could deduce it: not checked) */
    for (uint32_t i = 0; i < partial.parameter_count(); i++) {
        if (partial.parameter(i).pack && !found[i].found) {
            /* (none written for it: it expanded nothing) */
            deduced.append(Specializations(context).pack({}));
            continue;
        }
        if (!found[i].found)
            return false;
        deduced.append(found[i].argument);
    }
    Substitution substitution(context, partial.where(), partial.depth(),
                              arguments_of(deduced));
    (void)enclose(of, substitution);
    auto substituted = substitution.type(written);
    if (!substituted)
        return substituted.failure();
    if (!*substituted || equivalent(**substituted, target) != Equivalence::Same)
        return false;
    /* (ordering: "without considering ... constraints", and the arguments
       are the other's parameters, which decide nothing) */
    if (ordering)
        return true;
    for (uint32_t i = 0; i < partial.obligation_count(); i++) {
        auto valid = substitution.type(partial.obligation(i));
        if (!valid)
            return valid.failure();
        if (!*valid)
            return false;
    }
    /* [temp.class.spec.match]/2: "and the deduced template arguments
       satisfy the associated constraints of the partial specialization,
       if any" */
    Optional<Expression> constraint = partial.constraint();
    if (!constraint)
        return true;
    return constraint_satisfied(*constraint, partial, arguments_of(deduced),
                                partial.where());
}

/* [temp.class.order]/1's order over the matching partial
   specializations: one is better when it is more specialized and the
   other is not */
struct PartialOrder {
    TemplateRules &rules;
    const OwnedArray<Template> &matched;
    bool candidate(uint32_t) const
    {
        return true;
    }
    Analysed<bool> better(uint32_t a, uint32_t b)
    {
        auto more = rules.more_specialized(matched[a], matched[b]);
        if (!more)
            return more;
        auto less = rules.more_specialized(matched[b], matched[a]);
        if (!less)
            return less;
        if (*more != *less)
            return *more;
        /* [temp.class.order]/1: as function templates of the two
           specializations, so by their constraints when neither or both
           deduce ([temp.func.order]/2) */
        return *more &&
               rules.equivalent_parameters(matched[a], matched[b]) ==
                   Equivalence::Same &&
               ConstraintOrder(rules.context)
                   .more_constrained(matched[a], matched[b]);
    }
};

/*
 * [temp.class.spec.match]/1: which template `made`, `of`'s specialization
 * for `arguments`, is instantiated from: the one matching partial
 * specialization, the most specialized of several ([temp.class.order]),
 * or the primary template (none) when none matches.  The partial
 * specialization's deduced arguments in `deduced`.
 */
Analysed<Optional<Template>>
TemplateRules::instantiated_from(Template of, Class made,
                                 CheckedSpan<const TemplateArgument> arguments,
                                 OwnedArray<TemplateArgument> &deduced)
{
    /* (the matches' deduced arguments, one after another) */
    OwnedArray<Template> matched;
    OwnedArray<TemplateArgument> all;
    OwnedArray<uint32_t> counts;
    for (Optional<Template> partial = origin(of).first_partial(); partial;
         partial = partial->next_partial()) {
        OwnedArray<TemplateArgument> mine;
        auto matches = partial_matches(of, *partial, arguments,
                                       Type::of_class(made), mine);
        if (!matches)
            return matches.failure();
        if (!*matches)
            continue;
        matched.append(*partial);
        counts.append(mine.size());
        for (TemplateArgument argument : mine)
            all.append(argument);
    }
    PartialOrder order{.rules = *this, .matched = matched};
    auto choice = best_choice(order, matched.size());
    if (!choice)
        return choice.failure();
    if (!choice->best)
        return Optional<Template>();
    /* [temp.class.spec.match]/1: "If none of the specializations is more
       specialized than all of the other matching specializations, then
       the use of the class template is ambiguous and the program is
       ill-formed" */
    if (!choice->unique)
        return context.ill_formed(
            needed_at.value_or(made.where()), "temp.class.spec.match",
            "ambiguous partial specializations of '{}'", Type::of_class(made));
    uint32_t first = 0;
    for (uint32_t i = 0; i < *choice->best; i++)
        first += counts[i];
    Template chosen = matched[*choice->best];
    for (uint32_t i = 0; i < counts[*choice->best]; i++)
        deduced.append(all[first + i]);
    return Optional<Template>(chosen);
}

/*
 * [temp.class.order]/1: `a` is more specialized than `b` when `b` matches
 * `a`'s template-id ([temp.func.order]: deduction from a's arguments,
 * its parameters as unique types).
 */
Analysed<bool> TemplateRules::more_specialized(Template a, Template b)
{
    Type written = *a.partial_of();
    Specialization arguments =
        context.specialization(*written.as_dependent_specialization());
    OwnedArray<TemplateArgument> mine;
    for (TemplateArgument argument : arguments.arguments())
        mine.append(argument);
    OwnedArray<TemplateArgument> deduced;
    Restore<bool> partial(ordering, true);
    return partial_matches(b, b, arguments_of(mine), written, deduced);
}

} // namespace cplusplus::sema2

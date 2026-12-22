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

/* [temp.deduct.type]/8: the parameters of `depth` that `type` names in a
   deduced context, marked in `used` (a DependentName's qualifier is a
   non-deduced context, /5.1) */
static void deducible(const Context &context, Type type, uint16_t depth,
                      OwnedArray<bool> &used)
{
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
        if (bound.kind() == ExpressionKind::TemplateParameterValue &&
            bound.template_parameter().depth == depth &&
            bound.template_parameter().index < used.size())
            used[bound.template_parameter().index] = true;
        return;
    }
    /* [ext:clang_ext_vector_type]: T and N of an extended vector's; of
       vector_size T alone ([impl.clang]) */
    if (auto vector = type.as_vector()) {
        deducible(context, vector->element(), depth, used);
        if (!vector->has_dependent_size() || !vector->is_extended())
            return;
        Expression lanes = context.expression(vector->dependent_size());
        if (lanes.kind() == ExpressionKind::TemplateParameterValue &&
            lanes.template_parameter().depth == depth &&
            lanes.template_parameter().index < used.size())
            used[lanes.template_parameter().index] = true;
        return;
    }
    if (auto position = type.as_template_parameter()) {
        if (position->depth == depth && position->index < used.size())
            used[position->index] = true;
        return;
    }
    if (auto member = type.as_member_pointer()) {
        deducible(context, member->class_type(), depth, used);
        deducible(context, member->member_type(), depth, used);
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
        for (uint32_t i = 0; i < s.argument_count(); i++) {
            TemplateArgument argument = s.argument(i);
            if (argument.kind == TemplateArgumentKind::Type) {
                deducible(context, context.bound_type(argument.type), depth,
                          used);
                continue;
            }
            if (argument.kind != TemplateArgumentKind::Expression)
                continue;
            Expression e = context.expression(*argument.dependent);
            if (e.kind() == ExpressionKind::TemplateParameterValue &&
                e.template_parameter().depth == depth &&
                e.template_parameter().index < used.size())
                used[e.template_parameter().index] = true;
        }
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
    if (Checked checked = may_specialize(id, *of); !checked)
        return checked;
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
        if (parameter.pack &&
            (parameter.kind != TemplateParameterKind::Type ||
             static_cast<uint32_t>(parameter.position.index) + 1 !=
                 parameters.size()))
            return context.not_yet(parameter.where, "temp.variadic",
                                   "a partial specialization of this "
                                   "template parameter pack");
        if (parameter.kind == TemplateParameterKind::Template)
            return context.not_yet(parameter.where, "temp.param",
                                   "a template template-parameter");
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
    /* (the primary's own list names its pack where the primary has it) */
    bool own = parameters.size() == of->parameter_count() &&
               static_cast<bool>(of->trailing_pack()) ==
                   (!arguments.empty() && arguments.back().expansion) &&
               TemplateRules(context).own_arguments(depth, parameters.size(),
                                                    arguments.span());
    if (own && !constraints.joined) {
        Failed failed = context.ill_formed(
            id, "temp.class.spec",
            "class template partial specialization does not specialize any "
            "template argument; to define the primary template, remove the "
            "template argument list");
        /* [impl.clang] it is taken as the primary's redeclaration */
        if (of->constraint())
            return context.ill_formed(parameters[0].where, "temp.over.link",
                                      "requires clause differs in template "
                                      "redeclaration");
        return failed;
    }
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
    /* [temp.class.spec]/9.2: "The specialization shall be more specialized
       than the primary template": of the primary's own arguments, by its
       constraints */
    if (own && !ConstraintOrder(context).more_constrained(partial, *of)) {
        Failed failed = context.ill_formed(
            id, "temp.class.spec",
            "class template partial specialization is not more specialized "
            "than the primary template");
        context.note(of->where(), "template is declared here");
        return failed;
    }
    /* [temp.class.spec]/2: a distinct template, defined by the
       class-specifier, in the parameters' region */
    Class pattern = context.declare_hidden_class(
        context.scope(), context.location(id), name, *key);
    partial.set_pattern(context, pattern);
    AttributeEffects effects;
    if (Checked checked = class_attributes(written, effects, partial); !checked)
        return checked;
    pattern.add_symbol_attributes(context, effects.symbol);
    auto defined = class_body(written, pattern);
    if (!defined)
        return defined.failure();
    return done;
}

/*
 * [temp.class.spec.match]/2: "A partial specialization matches a given
 * actual template argument list if the template arguments of the partial
 * specialization can be deduced from the actual template argument list";
 * deduced, they are substituted into its template-id, which must then be
 * `target` ([temp.deduct.type]/1: "make P ... compatible with A").  The
 * deduced arguments in `deduced` (false: no match).
 */
Analysed<bool>
TemplateRules::partial_matches(Template partial, Optional<Template> of,
                               CheckedSpan<const TemplateArgument> actual,
                               Type target,
                               OwnedArray<TemplateArgument> &deduced)
{
    Type written = *partial.partial_of();
    /* [temp.mem]/1: its class's arguments replaced first */
    if (of) {
        Substitution around(context, partial.where());
        if (enclose(*of, around)) {
            auto within = around.type(written);
            if (!within)
                return within.failure();
            /* (one that depends on none of its own parameters is ill-formed:
               [temp.class.spec]/9.2) */
            if (!*within || !(*within)->as_dependent_specialization())
                return false;
            written = **within;
        }
    }
    Specialization pattern =
        context.specialization(*written.as_dependent_specialization());
    Restore<uint16_t> of_partial(depth, partial.depth());
    ScratchFrame<Deduced> found(context.scratch);
    for (uint32_t i = 0; i < partial.parameter_count(); i++)
        found.append({});
    pack.clear();
    pack_deduced = false;
    if (!deduce_list(pattern, actual, found))
        return false;
    /* [temp.class.spec.match]/3: a parameter left undeduced matches
       nothing (ill-formed when no list could deduce it: not checked) */
    for (uint32_t i = 0; i < partial.parameter_count(); i++) {
        if (partial.parameter(i).pack) {
            /* (none written for it: it expanded nothing) */
            for (TemplateArgument element : pack)
                deduced.append(element);
            continue;
        }
        if (!found[i].found)
            return false;
        deduced.append(found[i].argument);
    }
    Substitution substitution(context, partial.where(), partial.depth(),
                              arguments_of(deduced));
    if (of)
        (void)enclose(*of, substitution);
    auto substituted = substitution.type(written);
    if (!substituted)
        return substituted.failure();
    /* (ordering: "without considering ... constraints", and the arguments
       are the other's parameters, which decide nothing) */
    if (ordering)
        return *substituted &&
               equivalent(**substituted, target) == Equivalence::Same;
    if (!*substituted || !(**substituted == target))
        return false;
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
    return substitution.satisfied(*constraint);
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
        return *more && rules.equivalent_parameters(matched[a], matched[b]) &&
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
    /* [temp.mem]/1: of a class template specialization's member template,
       those of the class template's */
    Template primary = of;
    while (auto origin = primary.instantiated_from())
        primary = *origin->as_template();
    Optional<Template> member;
    if (Declaration(primary) != Declaration(of))
        member = of;
    for (Optional<Template> partial = primary.first_partial(); partial;
         partial = partial->next_partial()) {
        OwnedArray<TemplateArgument> mine;
        auto matches = partial_matches(*partial, member, arguments,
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
        return context.ill_formed(made.where(), "temp.class.spec.match",
                                  "ambiguous partial specializations of '{}'",
                                  Type::of_class(made));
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
    for (TemplateArgument argument : arguments.arguments()) {
        if (argument.expansion)
            return context.not_yet(a.where(), "temp.class.order",
                                   "partial ordering of partial "
                                   "specializations with packs");
        mine.append(argument);
    }
    OwnedArray<TemplateArgument> deduced;
    Restore<bool> partial(ordering, true);
    return partial_matches(b, none_value, arguments_of(mine), written, deduced);
}

} // namespace cplusplus::sema2

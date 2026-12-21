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
    if (auto position = type.as_template_parameter()) {
        if (position->depth == depth && position->index < used.size())
            used[position->index] = true;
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
    const ScratchFrame<TemplateParameter> &parameters)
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
        if (parameter.pack)
            return context.not_yet(parameter.where, "temp.variadic",
                                   "a partial specialization of a "
                                   "template parameter pack");
        if (parameter.kind == TemplateParameterKind::Template)
            return context.not_yet(parameter.where, "temp.param",
                                   "a template template-parameter");
    }
    ScratchFrame<SyntaxElement> items(context.scratch);
    template_argument_items(id.template_id().arguments(), &items);
    ScratchFrame<TemplateArgument> arguments(context.scratch);
    if (Checked checked = template_arguments(*of, items, id, &arguments);
        !checked)
        return checked.failure();
    /* [temp.class.spec]/8.3 (C++20's /9 bullet 3 as clang words it): the
       primary template's own arguments in order specialize nothing */
    bool own = arguments.size() == parameters.size();
    for (uint32_t i = 0; i < arguments.size() && own; i++) {
        TemplateArgument argument = arguments[i];
        TemplateParameterPosition position = parameters[i].position;
        if (argument.kind == TemplateArgumentKind::Type) {
            auto named =
                context.bound_type(argument.type).as_template_parameter();
            own = named && *named == position;
        } else if (argument.kind == TemplateArgumentKind::Expression) {
            Expression e = context.expression(*argument.dependent);
            own = e.kind() == ExpressionKind::TemplateParameterValue &&
                  e.template_parameter() == position;
        } else {
            own = false;
        }
    }
    if (own)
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
    uint16_t depth = 0;
    if (!parameters.empty())
        depth = parameters[0].position.depth;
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
            Failed failed = context.ill_formed(
                id, "basic.def.odr", "redefinition of '{}'", specialized);
            context.note(earlier->where(), "previous definition is here");
            return failed;
        }
    Template partial = context.declare_partial_specialization(
        *of, context.location(id), specialized, parameters);
    /* [temp.class.spec]/2: a distinct template, defined by the
       class-specifier, in the parameters' region */
    Class pattern = context.declare_hidden_class(
        context.scope(), context.location(id), name, *key);
    context.set_pattern(partial, pattern);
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
Analysed<bool> TemplateRules::partial_matches(
    Template partial, CheckedSpan<const TemplateArgument> given, Type target,
    OwnedArray<TemplateArgument> &deduced)
{
    /* (`given` may lie in a scratch frame below this one: copied first) */
    OwnedArray<TemplateArgument> actual;
    for (TemplateArgument argument : given)
        actual.append(argument);
    Type written = *partial.partial_of();
    Specialization pattern =
        context.specialization(*written.as_dependent_specialization());
    Restore<uint16_t> of_partial(depth, partial.depth());
    ScratchFrame<Deduced> found(context.scratch);
    for (uint32_t i = 0; i < partial.parameter_count(); i++)
        found.append({});
    for (uint32_t i = 0; i < pattern.argument_count(); i++) {
        TemplateArgument p = pattern.argument(i);
        TemplateArgument a = actual[i];
        if (p.kind == TemplateArgumentKind::Type) {
            if (a.kind != TemplateArgumentKind::Type ||
                !deduce_type(context.bound_type(p.type),
                             context.bound_type(a.type), found))
                return false;
            continue;
        }
        if (p.kind != TemplateArgumentKind::Expression)
            continue;
        /* [temp.deduct.type]/8: i, a non-type parameter alone (any other
           expression is a non-deduced context, /5.3) */
        Expression e = context.expression(*p.dependent);
        if (e.kind() != ExpressionKind::TemplateParameterValue ||
            e.template_parameter().depth != depth)
            continue;
        uint16_t index = e.template_parameter().index;
        if (found[index].found) {
            if (!(found[index].argument == a))
                return false;
            continue;
        }
        found.set(index, {.argument = a, .found = true});
    }
    /* [temp.class.spec.match]/3: a parameter left undeduced matches
       nothing (ill-formed when no list could deduce it: not checked) */
    for (Deduced parameter : found) {
        if (!parameter.found)
            return false;
        deduced.append(parameter.argument);
    }
    Substitution substitution(context, partial.where(), partial.depth(),
                              arguments_of(deduced));
    auto substituted = substitution.type(written);
    if (!substituted)
        return substituted.failure();
    return *substituted && **substituted == target;
}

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
    Optional<Template> chosen;
    for (Optional<Template> partial = of.first_partial(); partial;
         partial = partial->next_partial()) {
        OwnedArray<TemplateArgument> mine;
        auto matched =
            partial_matches(*partial, arguments, Type::of_class(made), mine);
        if (!matched)
            return matched.failure();
        if (!*matched)
            continue;
        if (chosen) {
            auto more = more_specialized(*partial, *chosen);
            if (!more)
                return more.failure();
            auto less = more_specialized(*chosen, *partial);
            if (!less)
                return less.failure();
            /* [temp.class.spec.match]/1: "If none of the specializations
               is more specialized than all of the other matching
               specializations, then the use of the class template is
               ambiguous and the program is ill-formed" */
            if (*more == *less)
                return context.ill_formed(made.where(), "temp.class.spec.match",
                                          "ambiguous partial specializations "
                                          "of '{}'",
                                          Type::of_class(made));
            if (!*more)
                continue;
        }
        chosen = partial;
        deduced = static_cast<OwnedArray<TemplateArgument> &&>(mine);
    }
    return chosen;
}

/*
 * [temp.class.order]/1: `a` is more specialized than `b` when `b` matches
 * `a`'s template-id ([temp.func.order]: deduction from a's arguments,
 * its parameters as unique types).  Only type arguments are ordered yet.
 */
Analysed<bool> TemplateRules::more_specialized(Template a, Template b)
{
    Type written = *a.partial_of();
    Specialization arguments =
        context.specialization(*written.as_dependent_specialization());
    OwnedArray<TemplateArgument> mine;
    for (TemplateArgument argument : arguments.arguments()) {
        if (argument.kind != TemplateArgumentKind::Type)
            return context.not_yet(a.where(), "temp.class.order",
                                   "partial ordering of partial "
                                   "specializations with non-type "
                                   "arguments");
        mine.append(argument);
    }
    OwnedArray<TemplateArgument> deduced;
    return partial_matches(b, arguments_of(mine), written, deduced);
}

} // namespace cplusplus::sema2

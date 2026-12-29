/*
 * alias-deduction.cpp: [over.match.class.deduct]/2, /3 the guides of an
 * alias template.
 *
 * The defining-type-id names a specialization of a class template C (an
 * alias of an alias names C's too: substitution has replaced it).  Each guide
 * f of C becomes a guide f' of the alias: f's template arguments are deduced
 * from the defining-type-id, f' takes the alias's parameters they name and
 * f's parameters left over, and its function type is f's with them.  f' keeps
 * f and f's arguments in its own parameters (Context::alias_guides), so that
 * a specialization of f' checks f's constraints and that the alias's
 * arguments are deducible from the class (/3, alias_guide_holds).
 */
module;

#include <stdint.h>

module cplusplus;

import :internal;
import :rules_template;
import :context;

extern "C++" {

namespace cplusplus::sema2
{

/* the defining-type-id of `alias` in its own parameters (a member alias
   template's names the members of its class's specialization) */
Analysed<Optional<Type>> ClassDeduction::aliased(Template alias) const
{
    ScratchFrame<TemplateArgument> own(context.scratch);
    for (TemplateParameter parameter : alias.parameters())
        own.append(Specializations(context).naming(parameter));
    auto type =
        TemplateRules(context).aliased_type(alias, own.span(), alias.where());
    if (!type)
        return type.failure();
    return Optional<Type>(*type);
}

Analysed<Optional<Template>>
ClassDeduction::aliased_class_template(Template alias) const
{
    auto found = aliased(alias);
    if (!found)
        return found.failure();
    if (!*found)
        return Optional<Template>();
    Type type = context.unqualified(**found);
    Optional<Template> of;
    if (auto written = type.as_dependent_specialization()) {
        of = context.specialization(*written).of();
    } else if (auto c = type.as_class()) {
        if (auto specialization = c->specialization())
            of = specialization->of();
        else
            of = Specializations(context).template_of(*c);
    }
    if (of &&
        (of->templated() != DeclarationKind::Class || of->parameter_position()))
        return Optional<Template>();
    return of;
}

Checked ClassDeduction::written_through(Template alias, Template through)
{
    auto of = aliased_class_template(through);
    if (!of)
        return of.failure();
    bool without = !*of;
    for (DeclarationIndex one : context.aliases_without_guides)
        without = without || one == through.index();
    if (without)
        context.aliases_without_guides.append(alias.index());
    return done;
}

bool ClassDeduction::arguments_of(
    Type type, Template of, ScratchFrame<TemplateArgument> &arguments) const
{
    type = context.unqualified(type);
    auto c = type.as_class();
    Optional<Specialization> specialization;
    if (auto written = type.as_dependent_specialization())
        specialization = context.specialization(*written);
    else if (c)
        specialization = c->specialization();
    if (specialization) {
        if (!(specialization->of() == of))
            return false;
        for (TemplateArgument argument : specialization->arguments())
            arguments.append(argument);
        return true;
    }
    if (!c)
        return false;
    auto named = Specializations(context).template_of(*c);
    if (!named || !(*named == of))
        return false;
    /* [temp.dep.type]/1: the current instantiation: of its own parameters */
    for (TemplateParameter parameter : of.parameters())
        arguments.append(Specializations(context).naming(parameter));
    return true;
}

Analysed<bool>
ClassDeduction::substituted(Substitution &substitution,
                            CheckedSpan<const TemplateArgument> arguments,
                            ScratchFrame<TemplateArgument> &made)
{
    if (arguments.empty())
        return true;
    TemplateArgument packed = Specializations(context).pack(arguments);
    return substitution.substituted_matched_prefix(packed.pack(), made);
}

Analysed<bool> ClassDeduction::deducible(Template alias, Template of, Type from,
                                         Location at)
{
    TemplateRules templates(context);
    auto written = aliased(alias);
    if (!written)
        return written.failure();
    if (!*written)
        return false;
    ScratchFrame<TemplateArgument> pattern(context.scratch);
    if (!arguments_of(**written, of, pattern))
        return false;
    ScratchFrame<TemplateArgument> actual(context.scratch);
    if (!arguments_of(from, of, actual) || pattern.size() != actual.size())
        return false;
    ScratchFrame<Deduced> deduced(context.scratch);
    for (uint32_t i = 0; i < alias.parameter_count(); i++)
        deduced.append({});
    templates.depth = alias.depth();
    for (uint32_t i = 0; i < pattern.size(); i++) {
        TemplateArgument one = pattern[i], given = actual[i];
        /* (the whole type is compared below) */
        (void)templates.deduce_list({&one, 1}, {&given, 1}, deduced);
    }
    ScratchFrame<TemplateArgument> found(context.scratch);
    for (uint32_t k = 0; k < alias.parameter_count(); k++) {
        TemplateParameter parameter = alias.parameter(k);
        Deduced d = deduced[k];
        if (d.found && parameter.kind == TemplateParameterKind::NonType &&
            !parameter.pack && context.value_type(parameter).is_dependent()) {
            auto matched = templates.matched_argument(alias, k, d.argument,
                                                      found.span(), at);
            if (!matched)
                return matched.failure();
            if (!*matched)
                return false;
            found.append(**matched);
            continue;
        }
        auto given = templates.argument_found(alias, k, d, found.span());
        if (!given)
            return given.failure();
        if (!*given)
            return false;
        found.append(**given);
    }
    if (auto constraint = TemplateRules::origin(alias).constraint()) {
        auto satisfied = templates.constraint_satisfied(*constraint, alias,
                                                        found.span(), at);
        if (!satisfied)
            return satisfied.failure();
        if (!holds(*satisfied)) {
            context.constraint_failures.deductions +=
                *satisfied == Satisfaction::UnsatisfiedByAssignment;
            return false;
        }
    }
    auto valid = templates.obligations_hold(alias, deduced, found.span());
    if (!valid || !*valid)
        return valid;
    auto named = templates.aliased_type(alias, found.span(), at);
    if (!named)
        return named.failure();
    return *named && **named == from;
}

Analysed<bool>
ClassDeduction::alias_guide_holds(const Context::AliasGuide &guide,
                                  Template made,
                                  CheckedSpan<const TemplateArgument> arguments)
{
    /* (copied: the substitution moves the scratch frames) */
    ScratchFrame<TemplateArgument> given(context.scratch);
    for (TemplateArgument argument : arguments)
        given.append(argument);
    ScratchFrame<TemplateArgument> written(context.scratch);
    for (uint32_t i = 0; i < guide.count; i++)
        written.append(context.alias_guide_arguments[guide.first + i]);
    Template alias = *context.declaration(guide.alias).as_template();
    Template from = *context.declaration(guide.from).as_template();
    Substitution substitution(context, made.where(), made.depth(),
                              given.span());
    (void)TemplateRules(context).enclose(made, substitution);
    ScratchFrame<TemplateArgument> of_from(context.scratch);
    auto valid = substituted(substitution, written.span(), of_from);
    if (!valid || !*valid)
        return valid;
    TemplateRules templates(context);
    ScratchFrame<Deduced> deduced(context.scratch);
    for (TemplateArgument argument : of_from)
        deduced.append({.argument = argument, .found = true});
    auto special = templates.deduced_specialization(from, deduced);
    if (!special)
        return special.failure();
    if (!*special)
        return false;
    Type returns = (**special).return_type();
    auto of = aliased_class_template(alias);
    if (!of)
        return of.failure();
    return deducible(alias, **of, returns, made.where());
}

Checked ClassDeduction::alias_guides(Template alias, Template of,
                                     const OwnedArray<Context::Guide> &guides,
                                     OwnedArray<Context::Guide> &made)
{
    for (Context::Guide guide : guides)
        if (Checked formed = alias_guide(alias, of, guide, made); !formed)
            return formed;
    return done;
}

void ClassDeduction::deduced_from_alias(
    Template f, const ScratchFrame<TemplateArgument> &returned,
    const ScratchFrame<TemplateArgument> &aliased,
    ScratchFrame<Deduced> &deduced)
{
    /* "the template arguments of the return type of f are deduced from the
       defining-type-id of A ... deduction does not fail if not all template
       arguments are deduced" ([impl.clang]: argument by argument) */
    TemplateRules templates(context);
    templates.depth = f.depth();
    for (uint32_t i = 0; i < returned.size(); i++) {
        TemplateArgument one = returned[i], given = aliased[i];
        (void)templates.deduce_list({&one, 1}, {&given, 1}, deduced);
    }
}

void ClassDeduction::parameters_named(Template alias,
                                      const ScratchFrame<Deduced> &deduced,
                                      ScratchFrame<bool> &used)
{
    uint16_t own = alias.depth();
    UnexpandedPacks named;
    named.every = true;
    for (Deduced d : deduced)
        if (d.found)
            unexpanded_packs(context, d.argument, named);
    for (uint32_t done_ = 0; done_ < named.size(); done_++) {
        UnexpandedPack one = named[done_];
        if (!one.parameter || one.parameter->depth != own ||
            one.parameter->index >= used.size() || used[one.parameter->index])
            continue;
        used.set(one.parameter->index, true);
        TemplateParameter parameter = alias.parameter(one.parameter->index);
        if (parameter.default_argument &&
            parameter.kind == TemplateParameterKind::Type)
            unexpanded_packs(context,
                             context.bound_type(parameter.default_type), named);
        if (parameter.default_value)
            unexpanded_packs(
                context, context.expression(*parameter.default_value), named);
        if (parameter.kind == TemplateParameterKind::NonType)
            unexpanded_packs(context, context.bound_type(parameter.type),
                             named);
    }
}

Checked ClassDeduction::take_alias_parameters(
    Template alias, uint16_t f_depth, Location at,
    const ScratchFrame<bool> &used, ScratchFrame<TemplateArgument> &alias_map,
    ScratchFrame<TemplateParameter> &parameters)
{
    for (uint32_t k = 0; k < used.size(); k++) {
        if (!used[k])
            continue;
        TemplateParameter parameter = alias.parameter(k);
        TemplateParameterPosition position = parameter.position;
        position.depth = f_depth;
        position.index = static_cast<uint16_t>(parameters.size());
        Substitution substitution(context, at, alias.depth(),
                                  {alias_map.span().data(), k});
        (void)TemplateRules(context).enclose(alias, substitution);
        if (Checked renumbered =
                renumber(substitution, at, position, parameter);
            !renumbered)
            return renumbered;
        alias_map.set(k, Specializations(context).naming(parameter));
        parameters.append(parameter);
    }
    return done;
}

Analysed<bool> ClassDeduction::take_guide_parameters(
    Template alias, Template f, Location at,
    const ScratchFrame<Deduced> &deduced,
    const ScratchFrame<TemplateArgument> &alias_map,
    ScratchFrame<TemplateArgument> &map,
    ScratchFrame<TemplateParameter> &parameters)
{
    for (uint32_t i = 0; i < f.parameter_count(); i++) {
        if (deduced[i].found) {
            Substitution substitution(context, at, alias.depth(),
                                      alias_map.span());
            (void)TemplateRules(context).enclose(alias, substitution);
            TemplateArgument one = deduced[i].argument;
            ScratchFrame<TemplateArgument> mapped(context.scratch);
            auto valid = substituted(substitution, {&one, 1}, mapped);
            if (!valid)
                return valid.failure();
            if (!*valid || mapped.size() != 1)
                return false;
            map.set(i, mapped[0]);
            continue;
        }
        TemplateParameter parameter = f.parameter(i);
        TemplateParameterPosition position = parameter.position;
        position.index = static_cast<uint16_t>(parameters.size());
        Substitution substitution(context, at, f.depth(),
                                  {map.span().data(), i});
        (void)TemplateRules(context).enclose(f, substitution);
        if (Checked renumbered =
                renumber(substitution, at, position, parameter);
            !renumbered)
            return renumbered.failure();
        map.set(i, Specializations(context).naming(parameter));
        parameters.append(parameter);
    }
    return true;
}

Analysed<Optional<Function>> ClassDeduction::alias_guide_function(
    Template of, Template f, Location at,
    const ScratchFrame<TemplateArgument> &returned,
    const ScratchFrame<TemplateArgument> &map)
{
    Function pattern = *f.pattern()->as_function();
    Substitution substitution(context, at, f.depth(), map.span());
    (void)TemplateRules(context).enclose(f, substitution);
    ScratchFrame<TemplateArgument> of_return(context.scratch);
    auto valid = substituted(substitution, returned.span(), of_return);
    if (!valid)
        return valid.failure();
    if (!*valid)
        return Optional<Function>();
    CheckedSpan<const TemplateArgument> return_arguments = of_return.span();
    bool dependent = false;
    for (TemplateArgument argument : of_return)
        dependent = dependent || context.is_dependent(argument);
    Optional<Type> returns;
    if (dependent) {
        returns = Specializations(context).written(of, return_arguments);
    } else {
        auto c = TemplateRules(context).class_specialization(
            of, return_arguments, at);
        if (!c)
            return c.failure();
        returns = Type::of_class(*c);
    }
    Optional<Class> of_pattern;
    if (auto declared_of = TemplateRules::origin(of).pattern())
        of_pattern = declared_of->as_class();
    if (of_pattern)
        substitution.outside(*of_pattern, *returns);
    auto list = substitution.parameters(pattern);
    if (!list)
        return list.failure();
    if (!*list)
        return Optional<Function>();
    if (substitution.names_member)
        return context.not_yet(at, "over.match.class.deduct",
                               "an alias template's guide of these "
                               "parameters");
    Function function = context.declare_hidden_function(
        of.scope(), at, of.name(), *returns, **list, ConstexprKind::None);
    if (pattern.is_deleted())
        function.mark_deleted(context);
    if (Checked explicit_ = TemplateRules(context).instantiate_explicit(
            substitution, pattern, function);
        !explicit_)
        return explicit_.failure();
    return Optional<Function>(function);
}

Analysed<bool> ClassDeduction::holds_without_parameters(
    Template alias, Template of, Template f, Location at,
    const ScratchFrame<TemplateArgument> &map, Type returns)
{
    /* (f' is formed by substituting: in no template definition) */
    Restore<bool> instantiating(context.instantiating, true);
    TemplateRules templates(context);
    ScratchFrame<Deduced> all(context.scratch);
    for (TemplateArgument argument : map)
        all.append({.argument = argument, .found = true});
    auto special = templates.deduced_specialization(f, all);
    if (!special)
        return special.failure();
    if (!*special)
        return false;
    return deducible(alias, of, returns, at);
}

/* /2: f' of the guide f, appended to `made` when one is formed */
Checked ClassDeduction::alias_guide(Template alias, Template of,
                                    Context::Guide guide,
                                    OwnedArray<Context::Guide> &made)
{
    Declaration declared = context.declaration(guide.declared);
    Location at = declared.where();
    /* a guide that is no template: itself, when the alias's arguments are
       deducible from what it returns */
    if (auto f = declared.as_function()) {
        auto holds = deducible(alias, of, f->return_type(), at);
        if (!holds)
            return holds.failure();
        if (*holds)
            made.append(guide);
        return done;
    }
    Template f = *declared.as_template();
    for (const Context::AliasGuide &earlier : context.alias_guides)
        if (earlier.alias == alias.index() && earlier.from == f.index()) {
            if (earlier.made)
                made.append({.declared = *earlier.made, .kind = guide.kind});
            return done;
        }
    /* f' is C's: f's parameters' depth, which the alias's own (a member
       alias template's is deeper) are renumbered to */
    uint16_t depth = of.depth();
    if (f.depth() != depth)
        return context.not_yet(at, "over.match.class.deduct",
                               "an alias template's guide of a member "
                               "deduction-guide");
    Function pattern = *f.pattern()->as_function();
    auto written = this->aliased(alias);
    if (!written)
        return written.failure();
    ScratchFrame<TemplateArgument> returned(context.scratch);
    bool specializes =
        *written && arguments_of(pattern.return_type(), of, returned);
    ScratchFrame<TemplateArgument> aliased(context.scratch);
    if (!specializes || !arguments_of(**written, of, aliased) ||
        returned.size() != aliased.size())
        return context.not_yet(at, "over.match.class.deduct",
                               "a guide of this return type for an alias "
                               "template");
    ScratchFrame<Deduced> deduced(context.scratch);
    for (uint32_t i = 0; i < f.parameter_count(); i++)
        deduced.append({});
    deduced_from_alias(f, returned, aliased, deduced);
    ScratchFrame<bool> used(context.scratch);
    for (uint32_t k = 0; k < alias.parameter_count(); k++)
        used.append(false);
    parameters_named(alias, deduced, used);

    ScratchFrame<TemplateArgument> alias_map(context.scratch);
    for (TemplateParameter parameter : alias.parameters())
        alias_map.append(Specializations(context).naming(parameter));
    /* f's arguments in the parameters of f', one of each of f's; then the
       parameters of f', appended while the others are only set */
    ScratchFrame<TemplateArgument> map(context.scratch);
    for (uint32_t i = 0; i < f.parameter_count(); i++)
        map.append({});
    ScratchFrame<TemplateParameter> parameters(context.scratch);
    if (Checked taken = take_alias_parameters(alias, depth, at, used, alias_map,
                                              parameters);
        !taken)
        return taken;
    auto mapped = take_guide_parameters(alias, f, at, deduced, alias_map, map,
                                        parameters);
    if (!mapped)
        return mapped.failure();
    if (!*mapped)
        return done;

    Context::AliasGuide record{.alias = alias.index(), .from = f.index()};
    auto formed = alias_guide_function(of, f, at, returned, map);
    if (!formed)
        return formed.failure();
    if (!*formed) {
        context.alias_guides.append(record);
        return done;
    }
    Function function = **formed;
    record.first = context.alias_guide_arguments.size();
    record.count = map.size();
    for (TemplateArgument argument : map)
        context.alias_guide_arguments.append(argument);
    if (parameters.empty()) {
        /* a template of no parameters is a function, f's constraints and
           deducibility checked now */
        auto holds = holds_without_parameters(alias, of, f, at, map,
                                              function.return_type());
        if (!holds)
            return holds.failure();
        if (*holds)
            record.made = function.index();
    } else {
        Template template_ = context.declare_hidden_template(
            of.scope(), at, of.name(), DeclarationKind::Function, parameters);
        template_.set_pattern(context, function);
        record.made = template_.index();
    }
    context.alias_guides.append(record);
    if (record.made)
        made.append({.declared = *record.made, .kind = guide.kind});
    return done;
}

} // namespace cplusplus::sema2

} // extern "C++"

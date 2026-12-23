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
#include "class-deduction.h"
#include "../../context/specializations.h"
#include "../../context/unexpanded.h"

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

bool ClassDeduction::arguments_of(Type type, Template of,
                                  OwnedArray<TemplateArgument> &arguments) const
{
    type = context.unqualified(type);
    if (auto written = type.as_dependent_specialization()) {
        Specialization s = context.specialization(*written);
        if (!(s.of() == of))
            return false;
        for (TemplateArgument argument : s.arguments())
            arguments.append(argument);
        return true;
    }
    auto c = type.as_class();
    if (!c)
        return false;
    if (auto s = c->specialization()) {
        if (!(s->of() == of))
            return false;
        for (TemplateArgument argument : s->arguments())
            arguments.append(argument);
        return true;
    }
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
                            OwnedArray<TemplateArgument> &made)
{
    if (arguments.empty())
        return true;
    TemplateArgument packed = Specializations(context).pack(arguments);
    ScratchFrame<TemplateArgument> found(context.scratch);
    auto valid =
        substitution.substituted_arguments(packed.pack(), found, 0, true);
    if (!valid || !*valid)
        return valid;
    for (TemplateArgument argument : found)
        made.append(argument);
    return true;
}

Analysed<bool> ClassDeduction::deducible(Template alias, Template of, Type from,
                                         Location at)
{
    TemplateRules templates(context);
    OwnedArray<TemplateArgument> pattern;
    OwnedArray<TemplateArgument> actual;
    auto written = aliased(alias);
    if (!written)
        return written.failure();
    if (!*written || !arguments_of(**written, of, pattern) ||
        !arguments_of(from, of, actual) || pattern.size() != actual.size())
        return false;
    ScratchFrame<Deduced> deduced(context.scratch);
    for (uint32_t i = 0; i < alias.parameter_count(); i++)
        deduced.append({});
    templates.depth = alias.depth();
    for (uint32_t i = 0; i < pattern.size(); i++)
        /* (the whole type is compared below) */
        (void)templates.deduce_list({&pattern[i], 1}, {&actual[i], 1}, deduced);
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
        if (d.found) {
            found.append(d.argument);
            continue;
        }
        if (parameter.pack) {
            found.append(Specializations(context).pack({}));
            continue;
        }
        Diagnostics::Trap trap(context);
        auto given = templates.default_argument(alias, k, found.span());
        if (!given && given.failure().why == Failure::Diagnosed &&
            trap.sprung()) {
            trap.answered();
            return false;
        }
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
            return satisfied;
        if (!*satisfied)
            return false;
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
    OwnedArray<TemplateArgument> given;
    for (TemplateArgument argument : arguments)
        given.append(argument);
    OwnedArray<TemplateArgument> written;
    for (uint32_t i = 0; i < guide.count; i++)
        written.append(context.alias_guide_arguments[guide.first + i]);
    Template alias = *context.declaration(guide.alias).as_template();
    Template from = *context.declaration(guide.from).as_template();
    Substitution substitution(context, made.where(), made.depth(),
                              {given.data(), given.size()});
    (void)TemplateRules(context).enclose(made, substitution);
    OwnedArray<TemplateArgument> of_from;
    auto valid =
        substituted(substitution, {written.data(), written.size()}, of_from);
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
    OwnedArray<TemplateArgument> returned;
    OwnedArray<TemplateArgument> aliased;
    auto written = this->aliased(alias);
    if (!written)
        return written.failure();
    if (!*written || !arguments_of(pattern.return_type(), of, returned) ||
        !arguments_of(**written, of, aliased) ||
        returned.size() != aliased.size())
        return context.not_yet(at, "over.match.class.deduct",
                               "a guide of this return type for an alias "
                               "template");
    uint16_t own = alias.depth();

    /* "the template arguments of the return type of f are deduced from the
       defining-type-id of A ... deduction does not fail if not all template
       arguments are deduced" ([impl.clang]: argument by argument) */
    OwnedArray<Deduced> found;
    {
        TemplateRules templates(context);
        ScratchFrame<Deduced> deduced(context.scratch);
        for (uint32_t i = 0; i < f.parameter_count(); i++)
            deduced.append({});
        templates.depth = depth;
        for (uint32_t i = 0; i < returned.size(); i++)
            (void)templates.deduce_list({&returned[i], 1}, {&aliased[i], 1},
                                        deduced);
        for (Deduced d : deduced)
            found.append(d);
    }

    /* the parameters of A that appear in the deductions, or in their
       default template arguments */
    OwnedArray<bool> used;
    used.resize_zeroed(alias.parameter_count());
    UnexpandedPacks named;
    named.every = true;
    for (Deduced d : found)
        if (d.found)
            unexpanded_packs(context, d.argument, named);
    for (uint32_t done_ = 0; done_ < named.size(); done_++) {
        UnexpandedPack one = named[done_];
        if (!one.parameter || one.parameter->depth != own ||
            one.parameter->index >= used.size() || used[one.parameter->index])
            continue;
        used[one.parameter->index] = true;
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

    OwnedArray<TemplateParameter> parameters;
    OwnedArray<TemplateArgument> alias_map;
    for (TemplateParameter parameter : alias.parameters())
        alias_map.append(Specializations(context).naming(parameter));
    for (uint32_t k = 0; k < used.size(); k++) {
        if (!used[k])
            continue;
        TemplateParameter parameter = alias.parameter(k);
        TemplateParameterPosition position = parameter.position;
        position.depth = depth;
        position.index = static_cast<uint16_t>(parameters.size());
        Substitution substitution(context, at, own, {alias_map.data(), k});
        (void)TemplateRules(context).enclose(alias, substitution);
        if (Checked renumbered =
                renumber(substitution, at, position, parameter);
            !renumbered)
            return renumbered;
        alias_map[k] = Specializations(context).naming(parameter);
        parameters.append(parameter);
    }

    Optional<Class> of_pattern;
    if (auto declared_of = TemplateRules::origin(of).pattern())
        of_pattern = declared_of->as_class();

    /* f's arguments in the parameters of f' */
    OwnedArray<TemplateArgument> map;
    for (uint32_t i = 0; i < f.parameter_count(); i++) {
        if (found[i].found) {
            Substitution substitution(context, at, own,
                                      {alias_map.data(), alias_map.size()});
            (void)TemplateRules(context).enclose(alias, substitution);
            TemplateArgument one = found[i].argument;
            OwnedArray<TemplateArgument> mapped;
            auto valid = substituted(substitution, {&one, 1}, mapped);
            if (!valid)
                return valid.failure();
            if (!*valid || mapped.size() != 1)
                return done;
            map.append(mapped[0]);
            continue;
        }
        TemplateParameter parameter = f.parameter(i);
        TemplateParameterPosition position = parameter.position;
        position.index = static_cast<uint16_t>(parameters.size());
        Substitution substitution(context, at, depth, {map.data(), i});
        (void)TemplateRules(context).enclose(f, substitution);
        if (Checked renumbered =
                renumber(substitution, at, position, parameter);
            !renumbered)
            return renumbered;
        map.append(Specializations(context).naming(parameter));
        parameters.append(parameter);
    }

    Context::AliasGuide record{.alias = alias.index(), .from = f.index()};
    Substitution substitution(context, at, depth, {map.data(), map.size()});
    (void)TemplateRules(context).enclose(f, substitution);
    OwnedArray<TemplateArgument> of_return;
    auto valid = substituted(substitution, {returned.data(), returned.size()},
                             of_return);
    if (!valid)
        return valid.failure();
    if (!*valid) {
        context.alias_guides.append(record);
        return done;
    }
    CheckedSpan<const TemplateArgument> return_arguments(of_return.data(),
                                                         of_return.size());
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
    if (of_pattern)
        substitution.outside(*of_pattern, *returns);
    auto list = substitution.parameters(pattern);
    if (!list)
        return list.failure();
    if (!*list) {
        context.alias_guides.append(record);
        return done;
    }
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
        return explicit_;
    record.first = context.alias_guide_arguments.size();
    record.count = map.size();
    for (TemplateArgument argument : map)
        context.alias_guide_arguments.append(argument);
    if (parameters.empty()) {
        /* a template of no parameters is a function, f's constraints and
           deducibility checked now */
        TemplateRules templates(context);
        ScratchFrame<Deduced> deduced(context.scratch);
        for (TemplateArgument argument : map)
            deduced.append({.argument = argument, .found = true});
        auto special = templates.deduced_specialization(f, deduced);
        if (!special)
            return special.failure();
        bool holds = special->has_value();
        if (holds) {
            auto deduces = deducible(alias, of, *returns, at);
            if (!deduces)
                return deduces.failure();
            holds = *deduces;
        }
        if (holds) {
            record.made = function.index();
            made.append({.declared = function.index(), .kind = guide.kind});
        }
        context.alias_guides.append(record);
        return done;
    }
    ScratchFrame<TemplateParameter> heads(context.scratch);
    for (TemplateParameter parameter : parameters)
        heads.append(parameter);
    Template template_ = context.declare_hidden_template(
        of.scope(), at, of.name(), DeclarationKind::Function, heads);
    template_.set_pattern(context, function);
    record.made = template_.index();
    context.alias_guides.append(record);
    made.append({.declared = template_.index(), .kind = guide.kind});
    return done;
}

} // namespace cplusplus::sema2

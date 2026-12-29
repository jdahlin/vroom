/*
 * class-deduction.cpp: [over.match.class.deduct] the guides of a class
 * template and the choice among them.
 *
 * A guide is a function, or a function template of the class template's
 * parameters followed by a constructor template's own, which no lookup
 * finds and nothing calls: it returns the simple-template-id it deduces.
 * Those of the constructors are made once, from their declarations as they
 * read outside the class (Substitution::outside); their constraints are
 * checked on the constructor's own declaration (guide_holds).
 */
#include "class-deduction.h"
#include "constraint-order.h"
#include "../../context/specializations.h"
#include "../expression/expressions.h"
#include "../initialization/initialization.h"
#include "../overload/candidate-functions.h"
#include "../overload/overload-resolution.h"
#include "../overload/user-conversion.h"

namespace cplusplus::sema2
{

Analysed<Type> ClassDeduction::deduced(Type placeholder, Location at,
                                       Expression argument, Form form)
{
    ScratchFrame<Expression> arguments(context.scratch);
    arguments.append(argument);
    return deduced(placeholder, at, arguments, form);
}

/* [temp.dep.expr]: whether the type of the argument `e`, or how many it is
   ([temp.variadic]/5), is known at instantiation only */
static bool waits_for_arguments(Expression e)
{
    return e.is_type_dependent() || e.type().is_instantiation_dependent() ||
           (e.kind() == ExpressionKind::Dependent &&
            e.dependent_form() == DependentForm::Expansion);
}

Analysed<Type>
ClassDeduction::deduced(Type placeholder, Location at,
                        const ScratchFrame<Expression> &arguments, Form form)
{
    Template named = *placeholder.as_deduced_class();
    bool list = form == Form::List || form == Form::CopyList;
    /* [temp.dep.type], [temp.dep.expr]/3: which template, or with which
       arguments, is known at instantiation */
    bool dependent = at_instantiation(named);
    for (Expression argument : arguments)
        dependent = dependent || waits_for_arguments(argument);
    ScratchFrame<Expression> clauses(context.scratch);
    bool designated = false;
    if (list)
        for (Expression clause : arguments[0].arguments()) {
            dependent = dependent || waits_for_arguments(clause);
            clauses.append(clause);
            designated =
                designated || clause.kind() == ExpressionKind::Designated;
        }
    if (dependent)
        return placeholder;
    Template of = named;
    bool alias = named.templated() == DeclarationKind::TypeAlias;
    if (alias) {
        auto aliased = aliased_class_template(named);
        if (!aliased)
            return aliased.failure();
        if (!*aliased) {
            Failed failed = context.ill_formed(
                at, "over.match.class.deduct",
                "alias template '{}' requires template arguments; argument "
                "deduction only allowed for class templates or alias "
                "templates",
                Declaration(named));
            context.note(named.where(), "template is declared here");
            return failed;
        }
        of = **aliased;
        for (DeclarationIndex one : context.aliases_without_guides)
            if (one == named.index())
                return context.ill_formed(
                    at, "over.match.class.deduct",
                    "no viable constructor or deduction guide for deduction "
                    "of template arguments of '{}'",
                    Declaration(named));
    } else if (of.templated() != DeclarationKind::Class) {
        return context.not_yet(at, "over.match.class.deduct",
                               "deduction for a placeholder of this kind");
    }
    const ScratchFrame<Expression> *elements = &arguments;
    if (list)
        elements = &clauses;
    /* the guides of this call alone */
    OwnedArray<Context::Guide> further;
    if (Checked made = make_guides(of, *elements, form, further); !made)
        return made.failure();
    /* (what a clause's designator names is known: the arguments are the
       initializer-clauses) */
    if (designated)
        for (uint32_t i = 0; i < clauses.size(); i++) {
            Expression clause = clauses[i];
            while (clause.kind() == ExpressionKind::Designated)
                clause = clause.operand();
            clauses.set(i, clause);
        }
    OwnedArray<Context::Guide> guides;
    Restore<Optional<DeclarationIndex>> aggregate(
        context.within.aggregate_candidate, none_value);
    for (Context::Guide guide : further) {
        guides.append(guide);
        if (guide.kind == GuideKind::Aggregate)
            context.within.aggregate_candidate = guide.declared;
    }
    for (uint32_t i = context.last_guide(of); i;) {
        guides.append(context.guides[i - 1]);
        i = context.guides[i - 1].earlier;
    }
    if (alias) {
        OwnedArray<Context::Guide> transformed;
        if (Checked made = alias_guides(named, of, guides, transformed); !made)
            return made.failure();
        guides.clear();
        for (Context::Guide guide : transformed)
            guides.append(guide);
    }
    bool converting = form == Form::Copy;
    Optional<Function> chosen;
    /* /4: "The first phase in [over.match.list] (considering
       initializer-list constructors) is omitted if the initializer list
       consists of a single expression of type cv U, where U is, or is
       derived from, a specialization of the class template"; and
       ([over.match.list]/1) for an empty list and a default constructor */
    bool first_phase = list;
    if (list && clauses.size() == 1) {
        auto copied = of_template(clauses[0].type(), of);
        if (!copied)
            return copied.failure();
        first_phase = !*copied;
    }
    if (list && clauses.empty())
        for (Context::Guide guide : guides) {
            Declaration declared = context.declaration(guide.declared);
            auto f = declared.as_function();
            if (auto t = declared.as_template())
                f = t->pattern()->as_function();
            first_phase = first_phase && f->parameters().required() != 0;
        }
    if (first_phase) {
        OverloadResolution resolution(context, at, named.name(), arguments);
        resolution.guides();
        if (Checked considered =
                consider({.list_only = true}, guides, arguments, resolution);
            !considered)
            return considered.failure();
        OverloadResolution::Attempt attempt(resolution);
        auto viable = resolution.any_viable(attempt);
        if (!viable)
            return viable.failure();
        if (*viable) {
            auto best = resolution.best_guide(attempt);
            if (!best)
                return best.failure();
            chosen = **best;
        }
    }
    if (!chosen) {
        OverloadResolution resolution(context, at, named.name(), *elements);
        resolution.guides();
        if (Checked considered = consider({.converting = converting}, guides,
                                          *elements, resolution);
            !considered)
            return considered.failure();
        OverloadResolution::Attempt attempt(resolution);
        auto best = resolution.best_guide(attempt);
        if (!best)
            return best.failure();
        chosen = **best;
    }
    /* [over.match.list]/1: "In copy-list-initialization, if an explicit
       constructor is chosen, the initialization is ill-formed." */
    if (form == Form::CopyList && chosen->is_explicit()) {
        Failed failed = context.ill_formed(
            at, "over.match.list",
            "class template argument deduction for '{}' selected an explicit "
            "constructor for copy-list-initialization",
            Declaration(named));
        context.note(chosen->where(), "explicit constructor declared here");
        return failed;
    }
    return context.qualified(chosen->return_type(), placeholder.qualifiers());
}

/* the guides of `of` that are not made yet, and `further`, those of the
   initializer's `elements` alone: declared where `of` is, not where it is
   named ([temp.dep.type]/1: no current instantiation of its parameters) */
Checked ClassDeduction::make_guides(Template of,
                                    const ScratchFrame<Expression> &elements,
                                    Form form,
                                    OwnedArray<Context::Guide> &further)
{
    EnteredScope declared_in(context, of.scope());
    Restore<Optional<Declaration>> outside(context.nesting.member_defined,
                                           none_value);
    Optional<Class> pattern;
    if (auto declared = TemplateRules::origin(of).pattern())
        pattern = declared->as_class();
    if (pattern && !pattern->is_defined())
        pattern = none_value;
    ScratchFrame<TemplateArgument> own(context.scratch);
    for (TemplateParameter parameter : of.parameters())
        own.append(Specializations(context).naming(parameter));
    Type written = Specializations(context).written(of, own.span());
    if (Checked made = member_guides(of); !made)
        return made;
    if (!pattern) {
        hypothetical_guides(of, written, true, further);
        return done;
    }
    if (context.begin_implicit_guides(of))
        if (Checked made = implicit_guides(of, written, *pattern); !made)
            return made;
    /* /1: "and the initializer is a non-empty braced-init-list or
       parenthesized expression-list" */
    if (form == Form::Copy || elements.empty())
        return done;
    auto made = aggregate_guide(of, written, *pattern, elements,
                                form == Form::List || form == Form::CopyList);
    if (!made)
        return made.failure();
    if (*made)
        further.append(
            {.declared = (**made).index(), .kind = GuideKind::Aggregate});
    return done;
}

Analysed<bool> ClassDeduction::of_template(Type type, Template of) const
{
    auto c = type.as_class();
    if (!c)
        return false;
    if (auto s = c->specialization(); s && s->of() == of)
        return true;
    if (Checked made = TemplateRules(context).complete(*c); !made)
        return made.failure();
    for (BaseClass base : c->bases()) {
        auto found = of_template(Type::of_class(base.base), of);
        if (!found || *found)
            return found;
    }
    return false;
}

bool ClassDeduction::takes_list(Function guide) const
{
    ParameterList parameters = guide.parameters();
    if (parameters.empty() || parameters.required() > 1)
        return false;
    Type taken = (*parameters.begin()).type;
    taken = taken.without_reference();
    if (taken.as_array())
        return false;
    InitializationRules initialization(context);
    if (auto written = taken.unqualified().dependent_specialization())
        return initialization.is_initializer_list(written->of());
    return initialization.initializer_list_element(taken).has_value();
}

Checked ClassDeduction::consider(Considered which,
                                 const OwnedArray<Context::Guide> &guides,
                                 const ScratchFrame<Expression> &arguments,
                                 OverloadResolution &resolution)
{
    CandidateFunctions functions(context, arguments);
    functions.converting(which.converting);
    OwnedArray<Candidate> candidates;
    for (Context::Guide guide : guides) {
        Declaration declared = context.declaration(guide.declared);
        auto f = declared.as_function();
        if (auto t = declared.as_template())
            f = t->pattern()->as_function();
        if (which.list_only && !takes_list(*f))
            continue;
        auto made = functions.of(declared);
        if (!made)
            return made.failure();
        if (!*made)
            continue;
        f = *made;
        /* [over.match.copy]/1.1: "The converting constructors
           ([class.conv.ctor]) of T are candidate functions." */
        if (which.converting && f->is_explicit())
            continue;
        candidates.append({.function = *f, .guide = guide.kind});
    }
    for (Candidate candidate : candidates)
        resolution.consider(candidate);
    return done;
}

/* the guides written for the member template `of` is instantiated from, with
   the arguments of the classes around it ([temp.inst]/3) */
Checked ClassDeduction::member_guides(Template of)
{
    Optional<Template> from;
    if (auto declared = of.instantiated_from())
        from = declared->as_template();
    if (!from || context.last_guide(of))
        return done;
    if (Checked made = member_guides(*from); !made)
        return made;
    OwnedArray<Context::Guide> guides;
    for (uint32_t i = context.last_guide(*from); i;) {
        guides.append(context.guides[i - 1]);
        i = context.guides[i - 1].earlier;
    }
    for (Context::Guide guide : guides) {
        if (guide.kind != GuideKind::Written)
            continue;
        Declaration declared = context.declaration(guide.declared);
        auto f = declared.as_function();
        auto t = declared.as_template();
        if (t)
            f = t->pattern()->as_function();
        Substitution substitution(context, declared.where());
        (void)TemplateRules(context).enclose(of, substitution);
        auto returns = substitution.type(f->return_type());
        if (!returns)
            return returns.failure();
        auto list = substitution.parameters(*f);
        if (!list)
            return list.failure();
        if (!*returns || !*list)
            return context.not_yet(declared.where(), "temp.deduct.guide",
                                   "a member deduction-guide invalid with the "
                                   "class's arguments");
        Function made = context.declare_hidden_function(
            of.scope(), declared.where(), of.name(), **returns, **list,
            ConstexprKind::None);
        if (Checked explicit_ = TemplateRules(context).instantiate_explicit(
                substitution, *f, made);
            !explicit_)
            return explicit_;
        if (!t) {
            context.add_guide(of, made, GuideKind::Written);
            continue;
        }
        ScratchFrame<TemplateParameter> parameters(context.scratch);
        for (TemplateParameter parameter : t->parameters())
            parameters.append(parameter);
        Template template_ = context.declare_hidden_template(
            of.scope(), declared.where(), of.name(), DeclarationKind::Function,
            parameters);
        template_.set_pattern(context, made);
        template_.constrain(context, t->constraints());
        if (Checked own = TemplateRules(context).member_parameters(substitution,
                                                                   template_);
            !own)
            return own;
        context.add_guide(of, template_, GuideKind::Written);
    }
    return done;
}

/* /1: "If C is not defined or does not declare any constructors, an
   additional function template derived as above from a hypothetical
   constructor C()."; "An additional function template derived as above from
   a hypothetical constructor C(C), called the copy deduction candidate." */
void ClassDeduction::hypothetical_guides(Template of, Type written,
                                         bool no_constructor,
                                         OwnedArray<Context::Guide> &guides)
{
    ScratchFrame<Type> types(context.scratch);
    if (no_constructor)
        guides.append({.declared = types_guide(of, written, types).index(),
                       .kind = GuideKind::Constructor});
    types.append(written);
    guides.append({.declared = types_guide(of, written, types).index(),
                   .kind = GuideKind::Copy});
}

Checked ClassDeduction::implicit_guides(Template of, Type written,
                                        Class pattern)
{
    OwnedArray<Declaration> constructors;
    Name name = Name::constructor_of(Declaration(pattern).name());
    for (Declaration d : context.lookup_in(pattern.members(), name))
        if (d.as_template() || !d.as_function()->is_implicit())
            constructors.append(d);
    /* (the others are made after one in error) */
    for (Declaration constructor : constructors)
        if (Checked made = constructor_guide(of, written, pattern, constructor);
            !made &&
            (made.failure().why != Failure::Diagnosed || context.is_trapping()))
            return made;
    OwnedArray<Context::Guide> further;
    hypothetical_guides(of, written, constructors.empty(), further);
    for (Context::Guide guide : further)
        context.add_guide(of, context.declaration(guide.declared), guide.kind);
    return done;
}

/* the guide of no constructor declared, for parameters of `types` */
Template ClassDeduction::types_guide(Template of, Type written,
                                     const ScratchFrame<Type> &types)
{
    FunctionParameters list = context.parameters_start();
    for (Type type : types)
        context.add_parameter(
            list, {.type = type, .where = of.where(), .name = none_value});
    Function guide = context.declare_hidden_function(
        of.scope(), of.where(), of.name(), written, list, ConstexprKind::None);
    ScratchFrame<TemplateParameter> parameters(context.scratch);
    for (TemplateParameter parameter : of.parameters())
        parameters.append(parameter);
    Template made =
        context.declare_hidden_template(of.scope(), of.where(), of.name(),
                                        DeclarationKind::Function, parameters);
    made.set_pattern(context, guide);
    made.constrain(context, {.joined = TemplateRules::origin(of).constraint()});
    return made;
}

/* `parameter` of a constructor template of `pattern`, as one of the guide:
   after the class template's and those before it, which `before` names */
Checked ClassDeduction::renumbered(Template of, Location at, Class pattern,
                                   Type written,
                                   CheckedSpan<const TemplateArgument> before,
                                   TemplateParameter &parameter)
{
    TemplateParameterPosition position = parameter.position;
    position.depth = of.depth();
    position.index =
        static_cast<uint16_t>(of.parameter_count() + before.size());
    Substitution substitution(context, at,
                              static_cast<uint16_t>(of.depth() + 1), before);
    (void)TemplateRules(context).enclose(of, substitution);
    substitution.outside(pattern, written);
    return renumber(substitution, at, position, parameter);
}

/* ... `written` substituted; [temp.param]/17: of a pack that expands the
   class template's, its pattern */
Analysed<StoredType> ClassDeduction::parameter_type(Substitution &substitution,
                                                    Location at,
                                                    StoredType written)
{
    Type type = context.bound_type(written);
    auto pattern = type.as_pack_expansion();
    auto made = substitution.type(pattern.value_or(type));
    if (!made)
        return made.failure();
    if (!*made)
        return context.not_yet(at, "over.match.class.deduct",
                               "deduction with a parameter of this type");
    if (pattern)
        return context.pack_expansion(**made).stored();
    return (*made)->stored();
}

/* [temp.param]: its type and default argument substituted; a type-constraint
   is checked on the constructor template's or the alias's own declaration */
Checked ClassDeduction::renumber(Substitution &substitution, Location at,
                                 TemplateParameterPosition position,
                                 TemplateParameter &parameter)
{
    parameter.position = position;
    parameter.type_constraint = none_value;
    if (parameter.kind == TemplateParameterKind::Template) {
        Template inner = context.parameter_template(parameter);
        if (inner.constraint())
            return context.not_yet(at, "over.match.class.deduct",
                                   "deduction with a constrained template "
                                   "template-parameter");
        ScratchFrame<TemplateParameter> own(context.scratch);
        OwnedArray<TemplateArgument> named;
        for (TemplateParameter one : inner.parameters()) {
            uint16_t depth = one.position.depth;
            one.position.depth = static_cast<uint16_t>(position.depth + 1);
            /* (its type may name the parameters around it and those before
               it) */
            if (one.kind == TemplateParameterKind::NonType &&
                !one.default_argument && !one.type_constraint &&
                context.value_type(one).is_dependent()) {
                auto around = parameter_type(substitution, at, one.type);
                if (!around)
                    return around.failure();
                Substitution before(context, at, depth,
                                    CheckedSpan<const TemplateArgument>(
                                        named.data(), named.size()));
                auto made = parameter_type(before, at, *around);
                if (!made)
                    return made.failure();
                one.type = *made;
            } else if (one.kind == TemplateParameterKind::Template ||
                       one.default_argument || one.type_constraint)
                return context.not_yet(at, "over.match.class.deduct",
                                       "deduction with a template "
                                       "template-parameter of these "
                                       "parameters");
            own.append(one);
            named.append(Specializations(context).naming(one));
        }
        Name name(0);
        if (parameter.name)
            name = *parameter.name;
        parameter.template_ = context
                                  .declare_template_parameter(
                                      parameter.where, name, own, position)
                                  .index();
        return done;
    }
    StoredType *type = &parameter.default_type;
    if (parameter.kind == TemplateParameterKind::NonType)
        type = &parameter.type;
    if (parameter.kind == TemplateParameterKind::NonType ||
        parameter.default_argument) {
        auto made = parameter_type(substitution, at, *type);
        if (!made)
            return made.failure();
        *type = *made;
    }
    if (parameter.default_value) {
        auto value = substitution.expression(
            context.expression(*parameter.default_value));
        if (!value)
            return value.failure();
        parameter.default_value = value->index();
    }
    return done;
}

Checked ClassDeduction::constructor_guide(Template of, Type written,
                                          Class pattern,
                                          Declaration constructor)
{
    Location at = constructor.where();
    Optional<Template> own = constructor.as_template();
    Optional<Function> declared = constructor.as_function();
    if (own)
        declared = own->pattern()->as_function();
    /* /1: "The template parameters are the template parameters of C followed
       by the template parameters (including default template arguments) of
       the constructor, if any.": all of the class template's depth */
    ScratchFrame<TemplateParameter> parameters(context.scratch);
    for (TemplateParameter parameter : of.parameters())
        parameters.append(parameter);
    OwnedArray<TemplateArgument> named;
    auto depth = static_cast<uint16_t>(of.depth() + 1);
    if (own)
        for (TemplateParameter parameter : own->parameters()) {
            if (Checked made =
                    renumbered(of, at, pattern, written,
                               {named.data(), named.size()}, parameter);
                !made)
                return made;
            named.append(Specializations(context).naming(parameter));
            parameters.append(parameter);
        }
    Substitution substitution(
        context, at, depth,
        CheckedSpan<const TemplateArgument>(named.data(), named.size()));
    (void)TemplateRules(context).enclose(of, substitution);
    substitution.outside(pattern, written);
    auto list = substitution.parameters(*declared);
    if (!list)
        return list.failure();
    /* (a member template's, of a specialization whose arguments make a
       parameter's type invalid) */
    if (!*list && !substitution.names_member) {
        Failed failed =
            invalid_type(context, at, "temp.inst",
                         "a type invalid with the template's arguments");
        return failed;
    }
    if (substitution.names_member)
        return context.not_yet(at, "over.match.class.deduct",
                               "deduction from a constructor of these "
                               "parameters");
    Function guide = context.declare_hidden_function(
        of.scope(), at, of.name(), written, **list, ConstexprKind::None);
    if (declared->is_deleted())
        guide.mark_deleted(context);
    if (Checked explicit_ = TemplateRules(context).instantiate_explicit(
            substitution, *declared, guide);
        !explicit_)
        return explicit_;
    Template made = context.declare_hidden_template(
        of.scope(), at, of.name(), DeclarationKind::Function, parameters);
    made.set_pattern(context, guide);
    made.constrain(context, {.joined = TemplateRules::origin(of).constraint()});
    made.mark_guide_of(context, constructor);
    GuideKind kind = GuideKind::Constructor;
    if (own)
        kind = GuideKind::ConstructorTemplate;
    context.add_guide(of, made, kind);
    return done;
}

/* /1.1: the conjunction of the associated constraints of the class template
   and of the constructor, of `guide`'s parameters */
Analysed<Optional<Expression>> ClassDeduction::constraint(Template guide)
{
    /* (an alias guide's is its origin's: the deducible constraint, which
       all of them have, orders none) */
    if (auto record = context.alias_guide(guide.index()))
        if (auto from = context.declaration(record->from).as_template())
            guide = *from;
    Optional<Expression> all = guide.constraint();
    auto from = guide.guide_of();
    if (!from)
        return all;
    Optional<Expression> constructors;
    uint32_t own_count = 0;
    if (auto own = from->as_template()) {
        constructors = own->constraint();
        own_count = own->parameter_count();
    } else {
        constructors = from->as_function()->trailing_requires_clause();
    }
    if (!constructors)
        return all;
    OwnedArray<TemplateArgument> named;
    for (uint32_t i = guide.parameter_count() - own_count;
         i < guide.parameter_count(); i++)
        named.append(Specializations(context).naming(guide.parameter(i)));
    Substitution substitution(
        context, guide.where(), static_cast<uint16_t>(guide.depth() + 1),
        CheckedSpan<const TemplateArgument>(named.data(), named.size()));
    (void)TemplateRules(context).enclose(guide, substitution);
    substitution.outside(*from->scope().owner()->as_class(),
                         guide.pattern()->as_function()->return_type());
    Deeper unevaluated(context.within.unevaluated);
    auto made = substitution.expression(*constructors);
    if (!made)
        return made.failure();
    if (!all)
        return Optional<Expression>(*made);
    auto both = ExpressionRules(context).logical_values(guide.where(), true,
                                                        *all, *made);
    if (!both)
        return both.failure();
    return Optional<Expression>(*both);
}

bool ClassDeduction::more_constrained(Template a, Template b)
{
    auto of_a = constraint(a);
    auto of_b = constraint(b);
    /* (a refusal is reported) */
    if (!of_a || !of_b || !*of_a)
        return false;
    if (!*of_b)
        return true;
    return ConstraintOrder(context).more_constrained(**of_a, **of_b, a.depth());
}

Analysed<bool>
TemplateRules::guide_holds(Template guide,
                           CheckedSpan<const TemplateArgument> arguments,
                           const ScratchFrame<Deduced> &deduced)
{
    Declaration from = *guide.guide_of();
    Optional<Template> own = from.as_template();
    Optional<Expression> constraint;
    uint32_t own_count = 0;
    uint32_t obligations = 0;
    if (own) {
        constraint = own->constraint();
        own_count = own->parameter_count();
        obligations = own->obligation_count();
    } else {
        constraint = from.as_function()->trailing_requires_clause();
    }
    if (!constraint && !obligations)
        return true;
    /* (copied: the substitution moves the scratch frames) */
    uint32_t first = guide.parameter_count() - own_count;
    OwnedArray<TemplateArgument> of_class;
    OwnedArray<TemplateArgument> of_own;
    uint32_t position = 0;
    for (TemplateArgument argument : arguments) {
        if (position++ < first)
            of_class.append(argument);
        else
            of_own.append(argument);
    }
    OwnedArray<bool> defaulted;
    for (uint32_t i = first; i < deduced.size(); i++)
        defaulted.append(!deduced[i].found);
    Template of = guide.pattern()
                      ->as_function()
                      ->return_type()
                      .dependent_specialization()
                      ->of();
    CheckedSpan<const TemplateArgument> class_arguments(of_class.data(),
                                                        of_class.size());
    auto made = class_specialization(of, class_arguments, guide.where());
    if (!made)
        return made.failure();
    Substitution substitution(
        context, guide.where(), static_cast<uint16_t>(guide.depth() + 1),
        CheckedSpan<const TemplateArgument>(of_own.data(), of_own.size()));
    substitution.enclosing(
        guide.depth(),
        context.elements(Specializations(context).pack(class_arguments)));
    (void)enclose(guide, substitution);
    substitution.outside(*from.scope().owner()->as_class(),
                         Type::of_class(*made));
    bool holds = true;
    if (constraint) {
        auto satisfied = substitution.satisfied(*constraint);
        if (!satisfied)
            return satisfied.failure();
        holds = sema2::holds(*satisfied);
        context.constraint_failures.deductions +=
            *satisfied == Satisfaction::UnsatisfiedByAssignment;
    }
    if (holds && obligations) {
        auto valid = TemplateRules(context).obligations_valid(
            *own, substitution,
            {.defaults = {defaulted.data(), defaulted.size()}});
        if (!valid)
            return valid.failure();
        holds = *valid;
    }
    if (substitution.names_member)
        return context.not_yet(from.where(), "over.match.class.deduct",
                               "deduction from a constructor whose "
                               "constraints name a member");
    return holds;
}

/* the type of the member of `c` that `clause`, a designated one, names alone
   (none: no member, or a nested or array designator) */
Optional<Type> ClassDeduction::designated_element(Class c, Expression clause)
{
    if (clause.kind() != ExpressionKind::Designated ||
        clause.designator().array ||
        clause.operand().kind() == ExpressionKind::Designated)
        return none_value;
    auto found = context.lookup_in(c.members(), clause.designator().member);
    auto first = found.first();
    if (!first)
        return none_value;
    auto member = first->as_data_member();
    if (!member)
        return none_value;
    return member->type();
}

Analysed<Optional<Template>>
ClassDeduction::aggregate_guide(Template of, Type written, Class pattern,
                                const ScratchFrame<Expression> &clauses,
                                bool braced)
{
    /* /1: "if C is defined and its definition satisfies the conditions for
       an aggregate class ([dcl.init.aggr]) with the assumption that any
       dependent base class has no virtual functions and no virtual base
       classes, ... and there are no deduction-guides for C" */
    bool aggregate = pattern.is_aggregate();
    for (uint32_t i = 0; i < pattern.dependent_base_count(); i++) {
        Class::DependentBase base = pattern.dependent_base(i);
        aggregate =
            aggregate && base.access == MemberAccess::Public && !base.virtual_;
    }
    for (Declaration d : pattern.members())
        if (auto using_ = d.as_base_using())
            aggregate = aggregate && !using_->constructors;
    for (uint32_t i = context.last_guide(of); i;) {
        aggregate =
            aggregate && context.guides[i - 1].kind != GuideKind::Written;
        i = context.guides[i - 1].earlier;
    }
    if (!aggregate)
        return Optional<Template>();
    Substitution substitution(context, of.where());
    (void)TemplateRules(context).enclose(of, substitution);
    substitution.outside(pattern, written);
    ScratchFrame<Type> types(context.scratch);
    /* /1: x_i is "a designated-initializer-clause": e_i is the element its
       designator names */
    if (!clauses.empty() && clauses[0].kind() == ExpressionKind::Designated) {
        for (Expression clause : clauses) {
            auto element = designated_element(pattern, clause);
            if (!element)
                return Optional<Template>();
            auto outside = substitution.type(*element);
            if (!outside)
                return outside.failure();
            if (!*outside)
                return Optional<Template>();
            Type type = **outside;
            ExpressionKind given = clause.operand().kind();
            if (type.as_array() && given == ExpressionKind::BracedList)
                type = context.reference_to(type, false);
            else if (type.as_array() && given == ExpressionKind::StringLiteral)
                type = context.reference_to(
                    context.qualified(type, {.const_ = true}), true);
            types.append(type);
        }
        return Optional<Template>(types_guide(of, written, types));
    }
    Clauses left{.list = clauses, .braced = braced};
    if (Checked made = class_elements(pattern, substitution, left, &types);
        !made)
        return made.failure();
    /* "If there is no such aggregate element e_i for any x_i, the aggregate
       deduction candidate is not added to the set." */
    if (left.left())
        return Optional<Template>();
    return Optional<Template>(types_guide(of, written, types));
}

/* the types of the parameters that take the clauses left, as the elements
   of the aggregate `c`: its base classes, then its members */
Checked ClassDeduction::class_elements(Class c, Substitution &substitution,
                                       Clauses &clauses,
                                       ScratchFrame<Type> *types)
{
    OwnedArray<Type> elements;
    uint32_t dependent = 0;
    uint32_t position = 0;
    for (BaseClass base : c.bases()) {
        while (dependent < c.dependent_base_count() &&
               c.dependent_base(dependent).position == position) {
            elements.append(c.dependent_base(dependent++).type);
            position++;
        }
        elements.append(Type::of_class(base.base));
        position++;
    }
    for (; dependent < c.dependent_base_count(); dependent++)
        elements.append(c.dependent_base(dependent).type);
    for (Declaration d : c.members())
        if (auto member = d.as_data_member();
            member && !(member->bit_width() && member->name() == Name(0)))
            elements.append(member->type());
    for (uint32_t i = 0; i < elements.size() && clauses.left(); i++) {
        /* "a trailing aggregate element that is a pack expansion is assumed
           to correspond to all remaining elements of the initializer list
           (if any)", the others to none */
        if (elements[i].as_pack_expansion()) {
            types->append(elements[i]);
            if (i + 1 == elements.size())
                clauses.next = clauses.list.size();
            continue;
        }
        if (Checked made = element(elements[i], substitution, clauses, types);
            !made)
            return made;
    }
    return done;
}

Checked ClassDeduction::element(Type type, Substitution &substitution,
                                Clauses &clauses, ScratchFrame<Type> *types)
{
    auto outside = substitution.type(type);
    if (!outside)
        return outside.failure();
    if (!*outside)
        return context.not_yet(clauses.list[clauses.next].where(),
                               "over.match.class.deduct",
                               "deduction from an aggregate's element of this "
                               "type");
    type = **outside;
    Expression clause = clauses.list[clauses.next];
    bool list = clause.kind() == ExpressionKind::BracedList;
    if (auto array = type.as_array()) {
        /* "if e_i is of array type and x_i is a braced-init-list or
           string-literal, T_i is an rvalue reference to the declared type
           of e_i" ([impl.clang], CWG2681: of a string-literal, an lvalue
           reference to the const-qualified type) */
        if (list || clause.kind() == ExpressionKind::StringLiteral) {
            clauses.next++;
            Type element = type;
            if (!list)
                element = context.qualified(type, {.const_ = true});
            types->append(context.reference_to(element, !list));
            return done;
        }
        /* "brace elision is not considered for any aggregate element that
           has a dependent non-array type or an array type with a
           value-dependent bound" */
        if (clauses.braced && array->has_bound() &&
            !array->has_dependent_bound()) {
            for (uint64_t i = 0; i < array->bound() && clauses.left(); i++)
                if (Checked made =
                        element(array->element(), substitution, clauses, types);
                    !made)
                    return made;
            return done;
        }
    }
    if (auto c = type.as_class(); c && clauses.braced && !list) {
        if (Checked made = TemplateRules(context).complete(*c); !made)
            return made;
        Type from = context.unqualified(clause.type());
        if (c->is_aggregate() && !(from == Type::of_class(*c)) &&
            !(from.as_class() && from.as_class()->derives_from(*c))) {
            if (from.as_class())
                return context.not_yet(clause.where(),
                                       "over.match.class.deduct",
                                       "deduction from an aggregate's "
                                       "element that a class converts to");
            return class_elements(*c, substitution, clauses, types);
        }
    }
    clauses.next++;
    types->append(type);
    return done;
}

} // namespace cplusplus::sema2

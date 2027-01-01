/*
 * argument-deduction.cpp: [temp.deduct] template argument deduction from
 * a function call ([temp.deduct.call]) and a type ([temp.deduct.type]),
 * and the specialization of a function template it names.
 *
 * Deduction matches a parameter type P of the pattern, of dependent
 * types, against the argument's type A (packs: pack-deduction.cpp).  Not
 * yet: a braced list, an overload set as an argument.
 */
module;

#include <algorithm>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <utility>

module cplusplus;

import :internal;
import :rules_template;
import :rules_declaration;
import :rules_overload;
import :rules_class;
import :context;

extern "C++" {

namespace cplusplus::sema
{

/* `argument` may be a template parameter of kind `kind`'s */
static bool of_kind(const TemplateArgument &argument,
                    TemplateParameterKind kind)
{
    switch (argument.kind) {
    case TemplateArgumentKind::Type:
        return kind == TemplateParameterKind::Type;
    case TemplateArgumentKind::Value:
    case TemplateArgumentKind::Expression:
        return kind == TemplateParameterKind::NonType;
    case TemplateArgumentKind::Template:
    case TemplateArgumentKind::DependentTemplate:
        return kind == TemplateParameterKind::Template;
    case TemplateArgumentKind::Pack:
        break;
    }
    return true;
}

/* [temp.arg.explicit]/3: "Trailing template arguments that can be
   deduced or obtained from default template-arguments may be omitted from
   the list of explicit template-arguments.  A trailing template parameter
   pack ... not otherwise deduced will be deduced as an empty sequence of
   template arguments."  One entry for each parameter, a pack's all the
   arguments from it on; more than the parameters is no candidate
   ([temp.deduct]/2) */
bool TemplateRules::specified_arguments(
    Template of, CheckedSpan<const TemplateArgument> specified,
    ScratchFrame<Deduced> &deduced)
{
    /* (`specified` may lie in a scratch frame below this one, which the
       appends below may move: copied first) */
    OwnedArray<TemplateArgument> given;
    for (TemplateArgument argument : specified)
        given.append(argument);
    uint32_t used = 0;
    for (TemplateParameter parameter : of.parameters()) {
        if (used == given.size()) {
            deduced.append({});
            continue;
        }
        /* [temp.deduct]/2: "The specified template arguments must match
           the template parameters in kind (i.e., type, non-type,
           template)." */
        uint32_t last = used + 1;
        if (parameter.pack)
            last = given.size();
        /* [temp.arg.explicit]/4: a pack of a known length takes that many */
        if (parameter.pack) {
            auto length = expanded_length(of, deduced.size(), of.where());
            if (!length)
                return false;
            if (*length) {
                if (given.size() - used < **length)
                    return false;
                last = used + **length;
            }
        }
        for (uint32_t i = used; i < last; i++)
            if (!of_kind(given[i], parameter.kind))
                return false;
        if (!parameter.pack) {
            deduced.append(
                {.argument = given[used++], .found = true, .explicit_ = true});
            continue;
        }
        TemplateArgument pack =
            Specializations(context).pack({given.data() + used, last - used});
        used = last;
        deduced.append({.argument = pack, .found = true, .explicit_ = true});
    }
    return used == given.size();
}

/* how many elements were specified for the packs `pattern` names */
uint32_t
TemplateRules::specified_elements(const TemplateArgument &pattern,
                                  const ScratchFrame<Deduced> &deduced) const
{
    UnexpandedPacks named;
    unexpanded_packs(context, pattern, named);
    uint32_t count = 0;
    for (const UnexpandedPack &pack : named) {
        if (!pack.parameter || pack.parameter->depth != depth)
            continue;
        Deduced d = deduced[pack.parameter->index];
        if (d.found && d.argument.kind == TemplateArgumentKind::Pack)
            count = context.elements(d.argument).argument_count();
    }
    return count;
}

/* [temp.deduct.call]/4.3: "the transformed A can be a derived class D of
   the deduced A": its class complete ([temp.inst]/2: "the completeness of
   the class type might affect the semantics of the program") */
Checked TemplateRules::complete_argument(Type parameter, Expression argument)
{
    parameter = parameter.without_reference();
    Type type = argument.type();
    /* (a pointer against a class deduces nothing: its class stays as it is) */
    if (auto pointer = parameter.as_pointer()) {
        parameter = pointer->pointee();
        if (auto passed = type.as_pointer())
            type = passed->pointee();
    }
    /* (a parameter that names no template parameter is not deduced) */
    if (!parameter.is_instantiation_dependent())
        return done;
    /* ("If P is a class and P has the form simple-template-id": nothing is
       deduced from another, as a typename-specifier's, by a base class) */
    if (parameter.as_array() ||
        (!parameter.as_class() &&
         !parameter.unqualified().as_dependent_specialization()))
        return done;
    if (!type.as_class())
        return done;
    return complete(type);
}

/* a specialization of a template (or of any: a template
   template-parameter's), a reference or a pointer to one, of which the
   argument's class is one too: it is deduced without a base class */
static bool same_template(const Context &context, Type parameter, Type argument)
{
    parameter = parameter.without_reference();
    auto pointer = parameter.as_pointer();
    auto passed = argument.as_pointer();
    if (pointer && passed) {
        parameter = pointer->pointee();
        argument = passed->pointee();
    }
    if (parameter.as_array())
        return false;
    auto written = parameter.unqualified().as_dependent_specialization();
    auto c = argument.as_class();
    if (!written || !c)
        return false;
    auto own = c->specialization();
    Template named = context.specialization(*written).of();
    return own && (named.parameter_position() || own->of() == named);
}

Analysed<bool> TemplateRules::deduce_completing(Type parameter,
                                                Expression argument,
                                                ScratchFrame<Deduced> &deduced)
{
    parameter = specified_alias_type(parameter, deduced).value_or(parameter);
    if (same_template(context, parameter, argument.type())) {
        OwnedArray<Deduced> before;
        for (Deduced d : deduced)
            before.append(d);
        if (deduce_from_argument(parameter, argument, deduced))
            return true;
        for (uint32_t i = 0; i < before.size(); i++)
            deduced.set(i, before[i]);
    }
    if (Checked complete = complete_argument(parameter, argument); !complete)
        return complete.failure();
    return deduce_from_argument(parameter, argument, deduced);
}

Analysed<Optional<Function>> TemplateRules::written_candidate(
    Template of, const ScratchFrame<Expression> &arguments,
    CheckedSpan<const TemplateArgument> written, Location at)
{
    called_at = at;
    ScratchFrame<TemplateArgument> matched_arguments(context.scratch);
    auto matched = matched_leading(of, written, matched_arguments, at);
    if (!matched)
        return matched.failure();
    if (!*matched)
        return Optional<Function>();
    return call_candidate(of, arguments, matched_arguments.span());
}

/* [over.ics.user]: a constructor of `to` or a conversion function of `from`
   may convert the one to the other */
Analysed<bool> TemplateRules::may_convert_by_user(Type from, Type to)
{
    if (auto c = from.as_class()) {
        OwnedArray<Declaration> functions;
        if (Checked found =
                UserConversionRules(context, false).visible(*c, functions);
            !found)
            return found.failure();
        if (c->is_closure() || !functions.empty())
            return true;
    }
    auto c = to.as_class();
    if (!c)
        return false;
    if (!to.is_complete())
        return true;
    for (Declaration d : context.lookup_in(
             c->members(), Name::constructor_of(Declaration(*c).name()))) {
        auto f = d.as_function();
        if (!f)
            return true;
        /* (a copy or move constructor's first is a reference to the class) */
        bool first = true;
        for (Parameter parameter : f->parameters()) {
            auto reference = parameter.type.as_reference();
            if (first &&
                (!reference || !(reference->referred().as_class() == c)))
                return true;
            first = false;
        }
        if (first && f->parameters().variadic())
            return true;
    }
    return false;
}

/* [temp.deduct.call]/10: "For each remaining parameter P with a type that was
   non-dependent before substitution of any explicitly-specified template
   arguments, if the corresponding argument A cannot be implicitly converted
   to P, deduction fails."  [impl.clang]: before the constraints are checked,
   which may ask for this very candidate, but for a conversion that may be a
   user-defined one: those (`user_defined`) after the constraints and before
   the specialization's type is formed */
Analysed<bool> TemplateRules::non_dependent_convert(
    Template of, CheckedSpan<const Expression> arguments, bool user_defined)
{
    ConversionSequenceRules conversions(context);
    conversions.user_defined = user_defined && converts_by_user;
    uint32_t i = 0;
    for (Parameter parameter : of.pattern()->as_function()->parameters()) {
        if (i == arguments.size() || parameter.type.as_pack_expansion())
            break;
        Expression argument = arguments[i++];
        if (parameter.type.is_dependent() || argument.is_type_dependent() ||
            argument.kind() == ExpressionKind::BracedList ||
            argument.kind() == ExpressionKind::OverloadSet)
            continue;
        Type to = parameter.type;
        if (auto reference = to.as_reference())
            to = reference->referred();
        else if (context.unqualified(argument.type()) ==
                     context.unqualified(to) &&
                 !to.as_class())
            continue;
        auto user =
            may_convert_by_user(argument.type(), context.unqualified(to));
        if (!user)
            return user;
        if (*user != user_defined)
            continue;
        auto sequence = conversions.implicit(argument, parameter.type);
        if (!sequence)
            return sequence.failure();
        if (sequence->form == ConversionSequence::Form::Bad)
            return false;
    }
    return true;
}

/* [class.copy.ctor]/5: "A member function template is never instantiated to
   produce a constructor signature of the form X(X)": seen of the arguments
   deduction matched, before a default argument is instantiated */
static bool copies_by_value(Context &context, Function constructor,
                            const ScratchFrame<Expression> &arguments)
{
    if (!constructor.is_constructor() || arguments.size() != 1 ||
        constructor.parameters().empty())
        return false;
    Class of = *constructor.object_class();
    if (context.unqualified(arguments[0].type()) != Type::of_class(of))
        return false;
    Type parameter = (*constructor.parameters().begin()).type;
    if (parameter.as_template_parameter())
        return true;
    auto written = parameter.as_dependent_specialization();
    auto made = of.specialization();
    return written && made &&
           context.specialization(*written).of() == made->of();
}

/* [temp.deduct.call]/1: "Template argument deduction is done by comparing
   each function template parameter type (call it P) ... with the type of
   the corresponding argument of the call (call it A)"; [temp.over]/1: a
   specialization deduction finds is a candidate, else there is none of
   the template ([temp.deduct]/8: a failure is no error) */
Analysed<Optional<Function>>
TemplateRules::call_candidate(Template of,
                              const ScratchFrame<Expression> &arguments,
                              CheckedSpan<const TemplateArgument> specified)
{
    Optional<Declaration> pattern = of.pattern();
    if (!pattern || !pattern->as_function())
        return Optional<Function>();
    Function function = *pattern->as_function();
    ParameterList parameters = function.parameters();
    /* [temp.deduct.call]/1: of the parameters a call's arguments match (one
       without an argument has a default argument, or is a pack's of no
       elements) */
    uint32_t required = 0;
    bool any_number = parameters.variadic();
    for (Parameter parameter : parameters) {
        if (parameter.type.as_pack_expansion())
            any_number = true;
        else if (!parameter.has_default)
            required++;
    }
    if ((arguments.size() > parameters.size() && !any_number) ||
        arguments.size() < required)
        return Optional<Function>();
    ScratchFrame<Deduced> deduced(context.scratch);
    if (!specified_arguments(of, specified, deduced))
        return Optional<Function>();
    depth = of.depth();
    class_parameters = 0;
    if (auto from = of.guide_of())
        if (auto owner = from->scope().owner(); owner && owner->as_class())
            if (auto class_template = owner->as_class()->class_template())
                class_parameters = class_template->parameter_count();
    uint32_t i = 0;
    uint32_t left = parameters.size();
    for (Parameter parameter : parameters) {
        left--;
        /* [temp.deduct.type]/1: nothing is deduced from a default
           argument */
        auto repeated = parameter.type.as_pack_expansion();
        if (i == arguments.size() && !repeated)
            break;
        if (!repeated) {
            auto matches =
                deduce_completing(parameter.type, arguments[i], deduced);
            if (!matches)
                return matches.failure();
            if (!*matches)
                return Optional<Function>();
            i++;
            continue;
        }
        TemplateArgument pattern_type = TemplateArgument::of_type(*repeated);
        /* /1: "When a function parameter pack appears in a non-deduced
           context ([temp.deduct.type]), the type of that pack is never
           deduced": one that is not the last, of as many arguments as were
           specified for it */
        if (left != 0) {
            i += specified_elements(pattern_type, deduced);
            continue;
        }
        /* /1: "For a function parameter pack that occurs at the end of the
           parameter-declaration-list, deduction is performed for each
           remaining argument of the call, taking the type P of the
           declarator-id of the function parameter pack as the
           corresponding function template parameter type." */
        PackDeduction pack(*this, pattern_type, deduced);
        pack.trailing_of_aggregate = context.within.aggregate_candidate ==
                                     Optional<DeclarationIndex>(of.index());
        for (; i < arguments.size(); i++) {
            pack.begin_element();
            auto matches = deduce_completing(*repeated, arguments[i], deduced);
            if (!matches)
                return matches.failure();
            if (!*matches)
                return Optional<Function>();
            pack.end_element(false);
        }
        if (!pack.finish())
            return Optional<Function>();
    }
    /* [temp.deduct]/5: "When all template arguments have been deduced or
       obtained from default template arguments, all uses of template
       parameters in the template parameter list of the template are
       replaced with the corresponding deduced or default argument
       values"; one neither is a failure (default arguments not yet) */
    /* (CWG1391: a parameter whose type has none of them is checked first) */
    if (copies_by_value(context, function, arguments))
        return Optional<Function>();
    auto convert = non_dependent_convert(of, arguments.span(), false);
    if (!convert)
        return convert.failure();
    if (!*convert)
        return Optional<Function>();
    return deduced_specialization(of, deduced, none_value, arguments.span());
}

/* [temp.deduct.conv]/1: "Template argument deduction is done by comparing the
   return type of the conversion function template (call it P) with the type
   that is required as the result of the conversion (call it A ...)" */
Analysed<Optional<Function>> TemplateRules::conversion_candidate(Template of,
                                                                 Type to)
{
    Optional<Declaration> pattern = of.pattern();
    if (!pattern || !pattern->as_function())
        return Optional<Function>();
    /* /2: "If P is a reference type, the type referred to by P is used in
       place of P" */
    Type p = pattern->as_function()->return_type();
    bool of_reference = false;
    if (auto reference = p.as_reference()) {
        p = reference->referred();
        of_reference = true;
    }
    /* /3: "If A is not a reference type: If P is an array type, the pointer
       type produced by the array-to-pointer standard conversion ... is used
       in place of P"; a function type likewise; "If P is a cv-qualified
       type, the top-level cv-qualifiers of P's type are ignored"; /4: "If A
       is a reference type, the type referred to by A is used" ([impl.clang]
       without its cv-qualifiers, but where P was a reference type) */
    Type a = to;
    auto referred = to.as_reference();
    if (referred)
        a = referred->referred();
    else if (auto array = p.as_array())
        p = context.pointer_to(array->element());
    else if (p.as_function_type())
        p = context.pointer_to(p);
    if (!referred || !of_reference) {
        p = context.unqualified(p);
        a = context.unqualified(a);
    }
    ScratchFrame<Deduced> deduced(context.scratch);
    for (uint32_t i = 0; i < of.parameter_count(); i++)
        deduced.append({});
    Restore<uint16_t> of_template(depth, of.depth());
    if (!deduce_type(p, a, deduced))
        return Optional<Function>();
    auto made = deduced_specialization(of, deduced);
    /* [impl.clang]: one whose explicit instantiation had errors is no
       candidate */
    if (made && *made && (*made)->has_failed_body() &&
        (*made)->explicitly() == Explicitly::Instantiated)
        return Optional<Function>();
    return made;
}

bool TemplateRules::conversion_as_specialized(Template a, Template b)
{
    ScratchFrame<Deduced> deduced(context.scratch);
    for (uint32_t i = 0; i < b.parameter_count(); i++)
        deduced.append({});
    Restore<uint16_t> of_b(depth, b.depth());
    Restore<bool> partial(ordering, true);
    return type_as_specialized(a.pattern()->as_function()->return_type(),
                               b.pattern()->as_function()->return_type(),
                               deduced);
}

/* [temp.func.order]/2, [temp.deduct.partial]/3.2: "In the context of a call
   to a conversion function, the return types of the conversion function
   templates are used." */
bool TemplateRules::more_specialized_conversion(Template a, Template b)
{
    bool as_a = conversion_as_specialized(a, b);
    bool as_b = conversion_as_specialized(b, a);
    if (as_a != as_b)
        return as_a;
    /* [temp.func.order]/6: by their constraints when the parameters and the
       return types are the same alone */
    return as_a && equivalent_parameters(a, b) == Equivalence::Same &&
           equivalent(a.pattern()->as_function()->return_type(),
                      b.pattern()->as_function()->return_type()) ==
               Equivalence::Same &&
           ConstraintOrder(context).more_constrained(a, b);
}

/* [temp.dep.constexpr]: whether the constraint of the member template `of`
   with `arguments` depends on its class template's parameters */
bool TemplateRules::class_decides(Expression constraint, Template of,
                                  CheckedSpan<const TemplateArgument> arguments)
{
    Diagnostics::Trap trap(context);
    Substitution substitution(context, of.where(), of.depth(), arguments);
    auto made = substitution.expression(constraint);
    if (trap.sprung())
        trap.answered();
    return made && made->is_value_dependent();
}

/* whether the value deduced for a non-type template parameter is of its type
   `declared`, as far as that is known */
bool TemplateRules::of_parameter_type(Type declared,
                                      const TemplateArgument &value) const
{
    if (declared.is_dependent() || declared.is_placeholder() ||
        declared.has_placeholder() || declared.as_deduced_class())
        return true;
    Type given = context.bound_type(value.type);
    return declared.without_reference().unqualified() ==
           given.without_reference().unqualified();
}

/* [temp.deduct]/8: what names the members that `of`, substituted into, does */
Context::UsedBy TemplateRules::substituted_use(Template of) const
{
    Context::UsedBy used = context.used_by;
    used.entity = Declaration(origin(of));
    used.deduced = none_value;
    if (auto constructor = of.guide_of()) {
        used.entity = *constructor;
        used.deduced = constructor->scope()
                           .outside_template_parameters()
                           .owner()
                           ->as_class();
    }
    return used;
}

Analysed<Optional<Function>>
TemplateRules::deduced_specialization(Template of,
                                      const ScratchFrame<Deduced> &deduced,
                                      Optional<SpecializationDeclared> own,
                                      CheckedSpan<const Expression> called_with)
{
    /* (a template's specialization for some arguments is one; what the
       arguments of a deduction guide make, or a declaration alone decides,
       is asked each time) */
    ScratchFrame<TemplateArgument> given(context.scratch);
    Optional<uint64_t> kept_by;
    if (!own && !constraints_later && !of.guide_of() && !context.watch())
        kept_by = given_arguments(deduced, given);
    if (!kept_by)
        return specialization_anew(of, deduced, own, called_with);
    DeducedFunctions::Key key{
        .of = of.index(), .given = *kept_by, .arguments = given.span()};
    uint32_t findings = context.substituted_types.current_findings();
    if (auto before = context.deduced_functions.find(key, findings);
        before.known) {
        if (!before.made)
            return Optional<Function>();
        auto convert = non_dependent_convert(of, called_with, true);
        if (!convert)
            return convert.failure();
        if (!*convert)
            return Optional<Function>();
        return context.declaration(*before.made).as_function();
    }
    OwnedArray<TemplateArgument> copied;
    for (TemplateArgument argument : given)
        copied.append(argument);
    key.arguments = {copied.data(), copied.size()};
    uint32_t errors = context.errors();
    uint32_t explained = context.constraint_failures.deductions;
    ClosureIndex closures = context.next_closure();
    bool unconverted = std::exchange(argument_unconverted, false);
    auto made = specialization_anew(of, deduced, own, called_with);
    unconverted = std::exchange(argument_unconverted, unconverted);
    /* ([expr.prim.lambda.closure]/1: a lambda-expression in a default template
       argument has another type each time) */
    if (!made || closures != context.next_closure())
        return made;
    Optional<DeclarationIndex> found;
    if (*made)
        found = Declaration(**made).index();
    /* (a failure that is an error, or is told of, each time; one of the
       call's arguments is theirs) */
    else if (unconverted || context.errors() != errors ||
             context.constraint_failures.deductions != explained ||
             findings != context.substituted_types.current_findings())
        return made;
    context.deduced_functions.keep(key, found, findings);
    return made;
}

/* the arguments `deduced` has, added to `given`, and which of them it has
   (none: more than a number tells, or a bound's value, whose type is not that
   of the parameter) */
Optional<uint64_t>
TemplateRules::given_arguments(const ScratchFrame<Deduced> &deduced,
                               ScratchFrame<TemplateArgument> &given)
{
    if (deduced.size() > 32)
        return none_value;
    uint64_t which = 0;
    for (Deduced d : deduced) {
        if (d.bound_value)
            return none_value;
        which = which << 2 | uint64_t{d.found} << 1 | uint64_t{d.explicit_};
        if (d.found)
            given.append(d.argument);
    }
    return which;
}

Analysed<Optional<Function>>
TemplateRules::specialization_anew(Template of,
                                   const ScratchFrame<Deduced> &deduced,
                                   Optional<SpecializationDeclared> own,
                                   CheckedSpan<const Expression> called_with)
{
    /* [temp.deduct]/8: "Access checking is done as part of the
       substitution process." */
    Restore<Context::UsedBy> used_by(context.used_by, substituted_use(of));
    ScratchFrame<TemplateArgument> found(context.scratch);
    for (uint32_t k = 0; k < deduced.size(); k++) {
        Deduced d = deduced[k];
        TemplateParameter parameter = of.parameter(k);
        auto declared = pack_declaration_valid(of, k, found.span(), of.where());
        if (!declared)
            return declared.failure();
        if (!*declared)
            return Optional<Function>();
        bool matched_type = true;
        if (d.found && !d.explicit_ && !parameter.pack &&
            parameter.kind == TemplateParameterKind::NonType &&
            d.argument.kind == TemplateArgumentKind::Value)
            matched_type =
                of_parameter_type(context.value_type(parameter), d.argument);
        /* [temp.deduct.type]/17: "if the type of i differs from the type of
           the corresponding template parameter ..., deduction fails": of a
           member template, whose class's arguments the type names */
        if (!matched_type && !d.bound_value)
            return Optional<Function>();
        if (d.found && parameter.kind == TemplateParameterKind::NonType &&
            !parameter.pack &&
            (!matched_type || context.value_type(parameter).is_dependent())) {
            /* [temp.deduct.type]/17: of the parameter's type, with the
               arguments before it */
            auto matched =
                matched_argument(of, k, d.argument, found.span(), of.where());
            if (!matched)
                return matched.failure();
            if (!*matched)
                return Optional<Function>();
            found.append(**matched);
            continue;
        }
        if (d.found && parameter.pack &&
            parameter.kind == TemplateParameterKind::NonType &&
            d.argument.kind == TemplateArgumentKind::Pack) {
            /* [temp.param]/17: a pack that expands an enclosing template's
               has as many elements as that (a deduction guide's, the class
               template's own) */
            auto length = expanded_length(of, k, of.where(), found.span());
            if (!length)
                return length.failure();
            Specialization given = context.elements(d.argument);
            if (*length && **length != given.argument_count())
                return Optional<Function>();
            OwnedArray<TemplateArgument> elements;
            for (TemplateArgument one : given.arguments()) {
                Optional<uint32_t> element;
                if (*length)
                    element = elements.size();
                auto matched = matched_argument(of, k, one, found.span(),
                                                of.where(), element);
                if (!matched)
                    return matched.failure();
                if (!*matched)
                    return Optional<Function>();
                elements.append(**matched);
            }
            found.append(Specializations(context).pack(
                {elements.data(), elements.size()}));
            continue;
        }
        /* (an error outside the immediate context, [temp.deduct]/9) */
        uint32_t errors = context.errors();
        auto given = argument_found(of, k, d, found.span());
        if (context.errors() != errors)
            context.note(of.where(),
                         "in instantiation of default argument for '{}' "
                         "required here",
                         of.name());
        note_substituting(of, deduced, errors);
        if (!given)
            return given.failure();
        if (!*given)
            return Optional<Function>();
        found.append(**given);
    }
    /* [temp.deduct]/5: "If the function template has associated
       constraints ([temp.constr.decl]), those constraints are checked for
       satisfaction ([temp.constr.constr]). If the constraints are not
       satisfied, type deduction fails." */
    Optional<Expression> constraint = origin(of).constraint();
    if (constraint && constraints_later &&
        class_decides(*constraint, of, found.span())) {
        constraints_undecided = true;
        constraint = none_value;
    }
    if (constraint) {
        uint32_t errors = context.errors();
        /* [class.access]/1: what it names is checked as the template's
           declaration does */
        /* [expr.prim.this]/2: this in its trailing requires-clause
           ([impl.clang]: a static member's too, never evaluated) */
        Optional<Type> object;
        if (auto owner = of.scope().owner())
            if (auto c = owner->as_class())
                object = Type::of_class(*c).qualified(
                    of.pattern()->as_function()->object_qualifiers());
        DeclaratorScope declared_in(context, of.scope(), object);
        auto satisfied =
            constraint_satisfied(*constraint, of, found.span(), of.where());
        if (!satisfied && called_at && context.errors() != errors)
            context.note(*called_at,
                         "while checking constraint satisfaction for template "
                         "'{}' required here",
                         Declaration(of));
        /* ([impl.clang]: the error made, the candidate is not viable) */
        if (!satisfied && called_at && context.errors() != errors)
            return Optional<Function>();
        if (!satisfied)
            return satisfied.failure();
        if (!holds(*satisfied)) {
            context.constraint_failures.deductions +=
                *satisfied == Satisfaction::UnsatisfiedByAssignment;
            return Optional<Function>();
        }
    }
    auto convert = non_dependent_convert(of, called_with, true);
    if (!convert)
        return convert.failure();
    if (!*convert) {
        argument_unconverted = true;
        return Optional<Function>();
    }
    auto valid = obligations_hold(of, found.span());
    if (!valid)
        return valid.failure();
    if (!*valid)
        return Optional<Function>();
    if (auto alias = context.alias_guide(of.index())) {
        auto holds =
            ClassDeduction(context).alias_guide_holds(*alias, of, found.span());
        if (!holds)
            return holds.failure();
        if (!*holds)
            return Optional<Function>();
    }
    if (of.guide_of()) {
        auto holds = guide_holds(of, found.span(), deduced);
        if (!holds)
            return holds.failure();
        if (!*holds)
            return Optional<Function>();
    }
    uint32_t errors = context.errors();
    auto made = function_specialization(of, found.span(), own);
    note_substituting(of, deduced, errors);
    if (!made)
        return made.failure();
    return *made;
}

void TemplateRules::note_substituting(Template of,
                                      const ScratchFrame<Deduced> &deduced,
                                      uint32_t errors)
{
    if (!called_at || context.errors() == errors || context.is_trapping())
        return;
    const char *how = "deduced";
    for (Deduced argument : deduced)
        if (argument.explicit_)
            how = "explicitly-specified";
    context.note(*called_at,
                 "while substituting {} template arguments into function "
                 "template '{}'",
                 how, of.name());
}

/* a non-type parameter's type, or those of a template
   template-parameter's parameters (an expansion of packs has as many
   types as they have elements: none to check) */
Analysed<bool> TemplateRules::pack_declaration_valid(
    Template of, uint32_t i, CheckedSpan<const TemplateArgument> earlier,
    Location at)
{
    TemplateParameter parameter = of.parameter(i);
    if (!parameter.pack)
        return true;
    if (parameter.kind == TemplateParameterKind::NonType) {
        Type type = context.bound_type(parameter.type);
        if (!type.is_dependent() || has_unexpanded_pack(context, type) ||
            type.as_pack_expansion())
            return true;
        /* ([impl.clang]: whether it is a type a non-type parameter may have
           is each element's to ask: a pack of void has none) */
        Substitution substitution(context, at, of.depth(), earlier);
        (void)enclose(of, substitution);
        auto made = substitution.type(type);
        if (!made)
            return made.failure();
        return made->has_value();
    }
    if (parameter.kind != TemplateParameterKind::Template)
        return true;
    Template inner = context.parameter_template(parameter);
    for (uint32_t j = 0; j < inner.parameter_count(); j++) {
        TemplateParameter of_inner = inner.parameter(j);
        if (of_inner.kind != TemplateParameterKind::NonType)
            continue;
        Type type = context.bound_type(of_inner.type);
        if (!type.is_dependent() || has_unexpanded_pack(context, type))
            continue;
        Substitution substitution(context, at, of.depth(), earlier);
        (void)enclose(of, substitution);
        auto made = substitution.type(type);
        if (!made)
            return made.failure();
        if (!*made)
            return false;
    }
    return true;
}

/* [temp.deduct]/8: the alias arguments the signature leaves out, with the
   arguments in place.  (a default template argument's were asked when it
   was made: argument_found()) */
Analysed<bool>
TemplateRules::obligations_hold(Template of,
                                CheckedSpan<const TemplateArgument> arguments)
{
    /* [expr.prim.this]/2: `this` in a member function's trailing return type */
    Optional<Class> in;
    if (auto owner = of.scope().owner())
        in = owner->as_class();
    Optional<Type> object;
    if (auto pattern = of.pattern())
        if (auto function = pattern->as_function())
            object = object_of_declaration(in, *function);
    DeclaratorScope declared_in(context, of.scope(), object);
    return obligations_of_use(of, arguments, of.where(), {});
}

/* [temp.explicit]/6, [basic.link]: a function returning `type` with the
   parameters `parameters` is of the type a declaration gives */
static bool of_types(Type type, ParameterList parameters,
                     Optional<Type> returns, ParameterList declared)
{
    if (returns && !(type == *returns))
        return false;
    if (parameters.size() != declared.size())
        return false;
    ParameterList::Iterator a = declared.begin();
    for (Parameter parameter : parameters) {
        /* [dcl.fct]/5: their own cv-qualifiers are no part of the type */
        if (!(parameter.type.unqualified() == (*a).type.unqualified()))
            return false;
        ++a;
    }
    return true;
}

bool TemplateRules::deduced_from_declaration(
    Template of, Optional<Type> returns, ParameterList declared,
    CheckedSpan<const TemplateArgument> specified,
    ScratchFrame<Deduced> &deduced)
{
    Optional<Declaration> pattern = of.pattern();
    if (!pattern || !pattern->as_function())
        return false;
    Function function = *pattern->as_function();
    ParameterList parameters = function.parameters();
    if (parameters.variadic() != declared.variadic())
        return false;
    /* [dcl.spec.auto]/13: "Redeclarations or specializations of a function
       or function template with a declared return type that uses a
       placeholder type shall also use that placeholder, not a deduced
       type." */
    if (returns && function.declared_return_type().has_placeholder() !=
                       returns->has_placeholder())
        return false;
    if (!specified_arguments(of, specified, deduced))
        return false;
    depth = of.depth();
    /* [temp.deduct.decl]/1: "P is the type of the function template being
       considered as a potential match and A is ... the function type from
       the declaration" (each parameter's type and the return type) */
    OwnedArray<TemplateArgument> ps;
    OwnedArray<TemplateArgument> as;
    for (Parameter parameter : parameters)
        ps.append(parameter_argument(parameter.type));
    for (Parameter parameter : declared)
        as.append(parameter_argument(parameter.type));
    /* ([temp.deduct]/2: with every argument specified there is nothing to
       deduce: the type they make is compared below, a parameter's own
       qualifiers dropped only then, /3) */
    bool specified_all = !of.first_pack();
    for (Deduced d : deduced)
        specified_all = specified_all && d.found;
    return specified_all ||
           (deduce_list({ps.data(), ps.size()}, {as.data(), as.size()}, deduced,
                        true) &&
            (!returns || function.return_type().has_placeholder() ||
             deduce_type(function.return_type(), *returns, deduced)));
}

Analysed<Optional<Function>> TemplateRules::declared_specialization(
    Template of, Optional<Type> returns, ParameterList declared,
    CheckedSpan<const TemplateArgument> specified,
    Optional<SpecializationDeclared> own)
{
    ScratchFrame<Deduced> deduced(context.scratch);
    if (!deduced_from_declaration(of, returns, declared, specified, deduced))
        return Optional<Function>();
    if (own) {
        SpecializationDeclared typed = *own;
        typed.returns = returns;
        typed.parameters = declared.declared();
        own = typed;
    }
    auto made = deduced_specialization(of, deduced, own);
    if (!made || !*made)
        return made;
    /* [temp.explicit]/6: the two declarations of one entity, of one type
       ([basic.link]) */
    Function f = **made;
    if (!of_types(f.return_type(), f.parameters(), returns, declared))
        return Optional<Function>();
    return made;
}

bool TemplateRules::deduce_from_overloads(Type parameter, Expression set,
                                          ScratchFrame<Deduced> &deduced)
{
    Type p = parameter;
    if (auto reference = p.as_reference())
        p = reference->referred();
    else if (!p.as_array())
        p = p.unqualified();
    bool to_function = static_cast<bool>(p.as_function_type());
    /* [temp.deduct.call]/6.1: "If the argument is an overload set containing
       one or more function templates, the parameter is treated as a
       non-deduced context"; [impl.clang]: of a template-id for a parameter
       that is of a function, each specialization its arguments give is
       tried */
    Type function_like = p;
    if (auto pointer = p.as_pointer())
        function_like = pointer->pointee();
    else if (auto member = p.as_member_pointer())
        function_like = member->member_type();
    bool each_specialization = set.overload_arguments().has_value() &&
                               function_like.as_function_type().has_value();
    OwnedArray<TemplateArgument> specified;
    if (each_specialization)
        for (TemplateArgument argument :
             context.specialization(*set.overload_arguments()).arguments())
            specified.append(argument);
    OwnedArray<Function> functions;
    bool open = false;
    for (uint32_t i = 0; i < set.overload_count(); i++) {
        Optional<Function> f = set.overload(i).as_function();
        if (!f) {
            if (!each_specialization)
                return true;
            auto made = TemplateRules(context).addressed_specialization(
                *set.overload(i).as_template(), none_value,
                {specified.data(), specified.size()}, set.where());
            /* (one with arguments still to deduce, from the target: /6.1) */
            if (!made || !*made) {
                open = true;
                continue;
            }
            f = *made;
        }
        /* ([dcl.spec.auto]/11: its type is known once it is defined) */
        if (f->has_undeduced_return())
            if (Checked defined = TemplateRules(context).define(*f);
                !defined || f->has_undeduced_return())
                continue;
        functions.append(*f);
    }
    OwnedArray<Deduced> before;
    for (Deduced d : deduced)
        before.append(d);
    OwnedArray<Deduced> only;
    uint32_t matches = 0;
    for (Function f : functions) {
        auto of = f.object_class();
        /* ([over.over]/4) */
        if (of && !set.overload_address())
            continue;
        /* ([ext:gnu_attributes]: no address to take) */
        if (f.first_sized_parameter())
            continue;
        auto named = ExpressionRules(context).needed_type(set.where(), f);
        /* (reported) */
        if (!named)
            return false;
        Type a = *named;
        if (of)
            a = context.member_pointer_to(Type::of_class(*of), a);
        else if (!to_function)
            a = context.pointer_to(a);
        for (uint32_t k = 0; k < before.size(); k++)
            deduced.set(k, before[k]);
        if (!deduce_type(p, a, deduced))
            continue;
        if (matches++ == 0)
            for (Deduced d : deduced)
                only.append(d);
    }
    for (uint32_t k = 0; k < before.size(); k++) {
        if (matches == 1)
            deduced.set(k, only[k]);
        else
            deduced.set(k, before[k]);
    }
    return matches != 0 || open;
}

Analysed<Optional<Function>> TemplateRules::addressed_specialization(
    Template of, Optional<FunctionType> target,
    CheckedSpan<const TemplateArgument> written, Location at)
{
    Optional<Declaration> pattern = of.pattern();
    if (!pattern || !pattern->as_function())
        return Optional<Function>();
    ScratchFrame<TemplateArgument> specified(context.scratch);
    auto matched = matched_leading(of, written, specified, at);
    if (!matched)
        return matched.failure();
    if (!*matched)
        return Optional<Function>();
    ScratchFrame<Deduced> deduced(context.scratch);
    if (!specified_arguments(of, specified.span(), deduced))
        return Optional<Function>();
    depth = of.depth();
    if (target) {
        Function function = *pattern->as_function();
        /* /2: "A placeholder type ([dcl.spec.auto]) in the return type of a
           function template is a non-deduced context", what is around it is
           not */
        Type returns = function.declared_return_type();
        if (returns.has_placeholder()) {
            auto part =
                placeholder_part(context, returns, target->return_type());
            if (!part)
                return Optional<Function>();
            returns =
                with_placeholder(context, function.where(), returns, *part);
        }
        ParameterList parameters = function.parameters();
        if (parameters.variadic() != target->is_variadic())
            return Optional<Function>();
        OwnedArray<TemplateArgument> ps;
        OwnedArray<TemplateArgument> as;
        for (Parameter parameter : parameters)
            ps.append(parameter_argument(parameter.type));
        for (Type given : target->parameter_types())
            as.append(parameter_argument(given));
        if (!deduce_list({ps.data(), ps.size()}, {as.data(), as.size()},
                         deduced, true) ||
            !deduce_type(returns, target->return_type(), deduced))
            return Optional<Function>();
    }
    auto made = deduced_specialization(of, deduced);
    /* /2: "the return type is determined from instantiation of the
       function body", which the target's type is compared with */
    if (target && made && *made && (**made).has_undeduced_return())
        if (Checked defined = define(**made); !defined)
            return defined.failure();
    return made;
}

/* [temp.deduct.call]/1: "If removing references and cv-qualifiers from P
   gives std::initializer_list<P'> or P'[N] for some P' and N and the
   argument is a non-empty initializer list ([dcl.init.list]), then
   deduction is performed instead for each element of the initializer list
   independently, taking P' as separate function template parameter types
   P'i and the ith initializer element as the corresponding argument.  In
   the P'[N] case, if N is a non-type template parameter, N is deduced
   from the length of the initializer list.  Otherwise, an initializer
   list argument causes the parameter to be considered a non-deduced
   context" */
bool TemplateRules::deduce_from_list(Type parameter, Expression list,
                                     ScratchFrame<Deduced> &deduced)
{
    Type p = parameter.without_reference();
    Optional<Type> element;
    if (auto array = p.as_array()) {
        element = array->element();
        if (array->has_dependent_bound()) {
            if (!list.argument_count() ||
                !deduce_value(context.expression(array->dependent_bound()),
                              context.value_argument(
                                  Type::fundamental(context.size_type()),
                                  ConstantValue::of(list.argument_count())),
                              true, deduced))
                return false;
        }
    } else if (auto written = p.unqualified().as_dependent_specialization()) {
        Specialization ps = context.specialization(*written);
        size_t length = 0;
        const char *spelled =
            context.spelling(Declaration(ps.of()).name(), &length);
        if (length == 16 && !memcmp(spelled, "initializer_list", 16) &&
            ps.argument_count() == 1 &&
            ps.argument(0).kind == TemplateArgumentKind::Type)
            element = context.bound_type(ps.argument(0).type);
    }
    if (!element)
        return true;
    for (Expression clause : list.arguments()) {
        if (clause.kind() == ExpressionKind::Designated)
            return true;
        if (!deduce_from_argument(*element, clause, deduced))
            return false;
    }
    return true;
}

/* [temp.arg.explicit]/3, [temp.alias]/2: the type `parameter`, F<T>, stands
   for when an alias template was specified for F */
Optional<Type>
TemplateRules::specified_alias_type(Type parameter,
                                    const ScratchFrame<Deduced> &deduced)
{
    if (ordering || parameter.as_array())
        return none_value;
    auto written = parameter.unqualified().as_dependent_specialization();
    if (!written)
        return none_value;
    Specialization pattern = context.specialization(*written);
    auto position = pattern.of().parameter_position();
    if (!position || position->depth != depth)
        return none_value;
    Deduced d = deduced[position->index];
    if (!d.explicit_ || d.argument.kind != TemplateArgumentKind::Template)
        return none_value;
    Template alias = context.named_template(d.argument);
    if (alias.templated() != DeclarationKind::TypeAlias)
        return none_value;
    ScratchFrame<TemplateArgument> given(context.scratch);
    for (TemplateArgument each : pattern.arguments())
        given.append(each);
    auto valid = arranged(alias, given, alias.where());
    if (!valid || !*valid)
        return none_value;
    auto type = aliased_type(alias, given.span(), alias.where());
    if (!type || !*type)
        return none_value;
    /* (cv-qualifiers on a reference or function type are ignored) */
    if ((*type)->as_reference() || (*type)->as_function_type())
        return **type;
    return context.qualified(**type, parameter.qualifiers());
}

/* [temp.deduct.call]/2-/4: P and A adjusted, then matched */
bool TemplateRules::deduce_from_argument(Type parameter, Expression argument,
                                         ScratchFrame<Deduced> &deduced)
{
    /* [temp.arg.explicit]/7: "Implicit conversions ([conv]) will be
       performed on a function argument to convert it to the type of the
       corresponding function parameter if the parameter type contains no
       template-parameters that participate in template argument
       deduction." */
    if (!names_undeduced(parameter, deduced))
        return true;
    /* ([over.over]: a template-id of one specialization is that one) */
    if (argument.kind() == ExpressionKind::OverloadSet) {
        auto single =
            OverloadedAddress::question(context).single_specialization(
                argument);
        if (!single)
            return false;
        argument = *single;
    }
    if (argument.kind() == ExpressionKind::OverloadSet)
        return deduce_from_overloads(parameter, argument, deduced);
    if (argument.kind() == ExpressionKind::BracedList)
        return deduce_from_list(parameter, argument, deduced);
    Type p = parameter;
    Type a = argument.type();
    if (auto reference = p.as_reference()) {
        /* /3: "If P is a reference type, the type referred to by P is
           used for type deduction"; "If P is a forwarding reference and
           the argument is an lvalue, the type 'lvalue reference to A' is
           used in place of A for type deduction" */
        Type referred = reference->referred();
        bool forwarding =
            !reference->is_lvalue() && referred.as_template_parameter() &&
            referred.as_template_parameter()->index >= class_parameters &&
            referred.qualifiers() == CvQualifiers{};
        if (forwarding && argument.category() == ValueCategory::Lvalue)
            a = context.reference_to(a, true);
        p = referred;
        /* /4.1 */
        if (a.as_function_type())
            p = context.unqualified(p);
    } else {
        /* /2: "If P is not a reference type: If A is an array type, the
           pointer type produced by the array-to-pointer standard
           conversion is used in place of A for type deduction; otherwise,
           If A is a function type, the pointer type produced by the
           function-to-pointer standard conversion ...; If A is a
           cv-qualified type, the top-level cv-qualifiers of A's type are
           ignored for type deduction"; "If P is a cv-qualified type, the
           top-level cv-qualifiers of P's type are ignored" */
        if (auto array = a.as_array())
            a = context.pointer_to(array->element());
        else if (a.as_function_type())
            a = context.pointer_to(a);
        a = context.unqualified(a);
        p = context.unqualified(p);
    }
    return deduce_or_base(p, a, deduced);
}

/* [temp.deduct.call]/4.3: "If P is a class and P has the form
   simple-template-id, then the transformed A can be a derived class D of
   the deduced A.  Likewise, if P is a pointer to a class of the form
   simple-template-id, the transformed A can be a pointer to a derived
   class D pointed to by the deduced A."  /5: "These alternatives are
   considered only if type deduction would otherwise fail.  If they yield
   more than one possible deduced A, the type deduction fails." */
bool TemplateRules::deduce_or_base(Type p, Type a,
                                   ScratchFrame<Deduced> &deduced)
{
    Type named = p;
    Type actual = a;
    auto p_pointer = p.as_pointer();
    auto a_pointer = a.as_pointer();
    if (p_pointer && a_pointer) {
        named = p_pointer->pointee();
        actual = a_pointer->pointee();
    }
    if (named.as_array() || actual.as_array())
        return deduce_type(p, a, deduced);
    auto pattern = named.unqualified().as_dependent_specialization();
    auto derived = actual.unqualified().as_class();
    if (!pattern || !derived || (!context.watch() && derived->bases().empty()))
        return deduce_type(p, a, deduced);
    OwnedArray<Deduced> before;
    for (Deduced d : deduced)
        before.append(d);
    if (deduce_type(p, a, deduced))
        return true;
    OwnedArray<Class> bases;
    base_matches(*derived, context.specialization(*pattern), bases);
    /* (a unit that does not define the class has it without any: it depends
       on the definition when there is one) */
    if (context.watch() && !bases.empty())
        context.uses_defined(*derived);
    OwnedArray<Deduced> only;
    Optional<Class> matched;
    /* (the list grows: a base that gives no deduction has its own bases
       tried) */
    for (uint32_t b = 0; b < bases.size(); b++) {
        Class c = bases[b];
        for (uint32_t i = 0; i < before.size(); i++)
            deduced.set(i, before[i]);
        Type base = Type::of_class(c).qualified(actual.qualifiers());
        if (!deduce_type(named, base, deduced)) {
            base_matches(c, context.specialization(*pattern), bases);
            continue;
        }
        /* ([impl.clang], CWG2303: a base class of another that matches is
           no other deduced A) */
        if (matched && (*matched == c || matched->derives_from(c)))
            continue;
        if (matched && !c.derives_from(*matched))
            return false;
        matched = c;
        only.clear();
        for (Deduced d : deduced)
            only.append(d);
    }
    for (uint32_t i = 0; i < only.size(); i++)
        deduced.set(i, only[i]);
    return !only.empty();
}

/* the base classes of `derived`, each once, that are specializations of
   `pattern`'s template (of any, a template template-parameter's); /4.3's
   note's resolution: none of a base that is one itself */
void TemplateRules::base_matches(Class derived, Specialization pattern,
                                 OwnedArray<Class> &found) const
{
    context.aside(true);
    BaseList direct = derived.bases();
    context.aside(false);
    for (BaseClass b : direct) {
        auto of = b.base.specialization();
        if (!of || (!pattern.of().parameter_position() &&
                    !(Declaration(of->of()) == Declaration(pattern.of())))) {
            base_matches(b.base, pattern, found);
            continue;
        }
        bool known = false;
        for (Class earlier : found)
            known = known || Declaration(earlier) == Declaration(b.base);
        if (!known)
            found.append(b.base);
    }
}

/* a template parameter P alone, of the template deduced for, deduced as
   `found`: each time the same (/2) */
bool TemplateRules::deduce_parameter(TemplateParameterPosition position,
                                     TemplateArgument found,
                                     ScratchFrame<Deduced> &deduced)
{
    /* (an enclosing template's parameter is known here) */
    if (position.depth != depth)
        return true;
    /* [ext:clang_vla]: no variably modified type is a template argument */
    if (found.kind == TemplateArgumentKind::Type &&
        context.bound_type(found.type).is_variably_modified())
        return false;
    Deduced earlier = deduced[position.index];
    /* (a specified pack's elements are PackDeduction's) */
    if (earlier.explicit_ &&
        earlier.argument.kind == TemplateArgumentKind::Pack)
        return true;
    if (earlier.explicit_ || (earlier.found && !earlier.of_bound))
        return same(earlier.argument, found);
    deduced.set(position.index, {.argument = found, .found = true});
    return true;
}

/* [dcl.type.class.deduct]/1: `given` is the placeholder for a deduced class
   `placeholder`, or a class it can be deduced as */
bool TemplateRules::stands_for_class(Type placeholder, Type given) const
{
    if (auto c = given.as_class())
        if (auto made = c->specialization())
            return context.deduced_class(made->of()) == placeholder;
    /* (a parameter so declared is an expression of no type yet) */
    return given == placeholder || given == context.dependent_type();
}

/* a non-type parameter P alone (each other expression a non-deduced
   context, /5.3) against the value `found`; /13: "When the value of the
   argument corresponding to a non-type template parameter P that is
   declared with a dependent type is deduced from an expression, the
   template parameters in the type of P are deduced from the type of the
   value"; /17: "if the type of i differs from the type of the
   corresponding template parameter of the template named by the enclosing
   simple-template-id, deduction fails ... If P has a form that contains
   [i], and if the type of i is not an integral type, deduction fails" */
bool TemplateRules::deduce_value(Expression parameter, TemplateArgument found,
                                 bool array_bound,
                                 ScratchFrame<Deduced> &deduced)
{
    if (!parameter.is_parameter_alone() ||
        parameter.template_parameter().depth != depth)
        return true;
    Type own = parameter.type();
    if (parameter.names_reference_parameter())
        own = context.reference_to(own, true);
    own = own.unqualified();
    /* [temp.deduct]/2: of a specified argument the type is known, also where
       the parameter's is an enclosing template's */
    Deduced specified = deduced[parameter.template_parameter().index];
    if (own.is_dependent() && specified.explicit_ &&
        specified.argument.kind == TemplateArgumentKind::Value)
        own = context.bound_type(specified.argument.type).unqualified();
    Type given = context.bound_type(found.type).unqualified();
    /* ([impl.clang]: another template's reference parameter, an expression
       of the type referred to) */
    if (own.is_dependent() && found.kind == TemplateArgumentKind::Expression &&
        context.expression(*found.dependent).names_reference_parameter())
        given = given.without_reference().unqualified();
    TemplateArgument value = found;
    /* (of a placeholder type: the value's, matched when all are deduced) */
    if (own == context.dependent_type())
        return deduce_parameter(parameter.template_parameter(), value, deduced);
    /* ([dcl.type.class.deduct]/1: a placeholder for a class, the class of
       the value or the same placeholder) */
    if (auto of = own.as_deduced_class(); of && !of->parameter_position()) {
        if (!stands_for_class(own, given))
            return false;
        return deduce_parameter(parameter.template_parameter(), value, deduced);
    }
    auto type_parameter = own.as_template_parameter();
    if (type_parameter && array_bound) {
        /* (/17: the bound's type may be any integral type, so that it gives
           way to one deduced elsewhere) */
        if (type_parameter->depth == depth &&
            !deduced[type_parameter->index].explicit_ &&
            !deduced[type_parameter->index].found)
            deduced.set(type_parameter->index,
                        {.argument = TemplateArgument::of_type(given),
                         .found = true,
                         .of_bound = true});
    } else if (own.is_dependent()) {
        if (!deduce_type(own, given, deduced))
            return false;
    } else if (ordering && own.as_class() && !(own == given)) {
        return false;
    } else if (!given.is_dependent() && !(own == given)) {
        if (!array_bound && !matching_partial)
            return false;
        if (!own.is_integral())
            return false;
        /* ([temp.deduct.partial]: of an array's bound, another template's
           parameter, which has no value) */
        if (array_bound && found.kind == TemplateArgumentKind::Expression)
            return deduce_parameter(parameter.template_parameter(), value,
                                    deduced);
        if (found.kind != TemplateArgumentKind::Value)
            return false;
        ConstantValue deduced_value = context.value_of(found);
        OperationValue converted = context.converted_value(
            deduced_value, given.fundamental_type(), own.fundamental_type());
        /* ([impl.clang]: a partial specialization's parameter of another
           integral type takes the value it can represent) */
        if (!array_bound &&
            !(context
                  .converted_value(converted.value, own.fundamental_type(),
                                   given.fundamental_type())
                  .value == deduced_value))
            return false;
        value = context.value_argument(own, converted.value);
    }
    TemplateParameterPosition position = parameter.template_parameter();
    bool first = !deduced[position.index].found;
    if (!deduce_parameter(position, value, deduced))
        return false;
    if (array_bound && first) {
        Deduced bound = deduced[position.index];
        bound.bound_value = true;
        deduced.set(position.index, bound);
    }
    return true;
}

/* [temp.deduct]/2: "the specified template argument values are
   substituted for the corresponding template parameters" before anything
   is deduced: P a specified parameter converted to the type of the
   parameter it is the argument of, its value A's or no match (none: P is
   no specified parameter) */
Optional<bool>
TemplateRules::agrees_with_specified(Expression p, TemplateArgument a,
                                     const ScratchFrame<Deduced> &deduced) const
{
    if (a.kind != TemplateArgumentKind::Value)
        return none_value;
    p = p.without_conversions();
    if (p.kind() != ExpressionKind::TemplateParameterValue ||
        p.template_parameter().depth != depth)
        return none_value;
    Deduced given = deduced[p.template_parameter().index];
    if (!given.explicit_ || given.argument.kind != TemplateArgumentKind::Value)
        return none_value;
    FundamentalType from =
        context.bound_type(given.argument.type).representation();
    FundamentalType to = context.bound_type(a.type).representation();
    if (from == FundamentalType::None || to == FundamentalType::None)
        return none_value;
    ConstantValue specified = context.value_of(given.argument);
    return context.converted_value(specified, from, to).value ==
           context.value_of(a);
}

/* [temp.deduct.type]/8, TT<T> and TT<i>: one template argument P of a
   template-id matched against A's */
bool TemplateRules::deduce_argument(TemplateArgument p, TemplateArgument a,
                                    ScratchFrame<Deduced> &deduced)
{
    switch (p.kind) {
    case TemplateArgumentKind::Type:
        if (a.kind != TemplateArgumentKind::Type)
            return false;
        /* (no conversion makes one argument, or a function type's
           parameter, another's) */
        if (!context.bound_type(p.type).is_dependent())
            return p == a;
        return deduce_type(context.bound_type(p.type),
                           context.bound_type(a.type), deduced);
    case TemplateArgumentKind::Value:
        return p == a;
    case TemplateArgumentKind::Expression:
        if (a.kind != TemplateArgumentKind::Value &&
            a.kind != TemplateArgumentKind::Expression)
            return false;
        if (auto same_value = agrees_with_specified(
                context.expression(*p.dependent), a, deduced))
            return *same_value;
        return deduce_value(context.expression(*p.dependent), a, false,
                            deduced);
    /* [temp.deduct.type]/5: a nested-name-specifier's is not deduced */
    case TemplateArgumentKind::DependentTemplate:
        return true;
    case TemplateArgumentKind::Template: {
        if (a.kind != TemplateArgumentKind::Template)
            return false;
        auto position = context.named_template(p).parameter_position();
        if (position && position->depth == depth)
            return deduce_parameter(*position, a, deduced);
        /* (a member template of the class template around: which it is here, the
           substituted list says) */
        auto around = Declaration(context.named_template(p)).scope().owner();
        bool member =
            around && around->as_class() && around->as_class()->is_pattern();
        return position.has_value() || member || same(p, a);
    }
    case TemplateArgumentKind::Pack:
        break;
    }
    if (a.kind != TemplateArgumentKind::Pack)
        return false;
    ScratchFrame<TemplateArgument> ps(context.scratch);
    flatten(context.elements(p), ps);
    ScratchFrame<TemplateArgument> as(context.scratch);
    flatten(context.elements(a), as);
    return deduce_list(ps.span(), as.span(), deduced);
}

/* /8, TT<T>, TT<i>, TT<TT>, TT<>: P's template-id against A, a
   specialization of the same template or, of a template
   template-parameter, of any (in partial ordering a dependent
   template-id) */
bool TemplateRules::deduce_specialization(Specialization pattern, Type argument,
                                          ScratchFrame<Deduced> &deduced)
{
    /* [impl.clang] the template-id of a builtin template,
       __type_pack_element<I, T...>, is a non-deduced context */
    if (!ordering && context.builtin_template_of(pattern.of()))
        return true;
    Optional<Specialization> actual;
    if (auto written = argument.as_dependent_specialization())
        actual = context.specialization(*written);
    else if (auto c = argument.as_class())
        actual = c->specialization();
    if (!actual)
        return false;
    auto parameter = pattern.of().parameter_position();
    if (parameter && parameter->depth == depth) {
        /* ([temp.arg.template]/3: A's template matches P's parameters:
           template <auto...> class L is not deduced from list<> of
           template <class...> struct list) */
        if (!actual->of().parameter_position()) {
            Diagnostics::Trap trap(context);
            Checked matches =
                template_matches(pattern.of(), actual->of(),
                                 Declaration(pattern.of()).where(), {}, {});
            if (trap.sprung())
                trap.answered();
            if (!matches)
                return false;
        }
        if (!deduce_parameter(
                *parameter, TemplateArgument::of_template(actual->of().index()),
                deduced))
            return false;
        ScratchFrame<TemplateArgument> ps(context.scratch);
        flatten(pattern, ps);
        ScratchFrame<TemplateArgument> as(context.scratch);
        flatten(*actual, as);
        /* ([impl.clang], P0522: A's further arguments are its template's
           defaults; P3310: in partial ordering those written in A are the
           deduced template's, L<T, U, V> at least as specialized as
           L<T, U>) */
        if (ordering && !ps.empty() && !ps[ps.size() - 1].expansion &&
            as.size() > ps.size() && !as[as.size() - 1].expansion) {
            as.truncate(ps.size());
            took_defaults = true;
        }
        if (!ps.empty() && !ps[ps.size() - 1].expansion)
            while (as.size() > ps.size() &&
                   as.size() <= actual->of().parameter_count() &&
                   actual->of().parameter(as.size() - 1).default_argument) {
                context.uses_default(actual->of().parameter(as.size() - 1));
                as.truncate(as.size() - 1);
            }
        return deduce_list(ps.span(), as.span(), deduced);
    }
    Template p_template = origin(pattern.of());
    Template a_template = origin(actual->of());
    if (!(Declaration(p_template) == Declaration(a_template)))
        return false;
    /* (a list whose parameters an expansion leaves unknown is matched as
       written) */
    bool arranged_list = pattern.argument_count() == actual->argument_count();
    for (TemplateArgument p : pattern.arguments())
        arranged_list = arranged_list && !p.expansion;
    ScratchFrame<TemplateArgument> ps(context.scratch);
    if (arranged_list)
        for (TemplateArgument p : pattern.arguments())
            ps.append(p);
    else
        flatten(pattern, ps);
    ScratchFrame<TemplateArgument> as(context.scratch);
    if (arranged_list)
        for (TemplateArgument a : actual->arguments())
            as.append(a);
    else
        flatten(*actual, as);
    return deduce_list(ps.span(), as.span(), deduced);
}

/* a function parameter's type as an argument of a list: a pack's an
   expansion ([temp.deduct.type]/10) */
TemplateArgument TemplateRules::parameter_argument(Type parameter)
{
    auto repeated = parameter.as_pack_expansion();
    /* ([dcl.fct]/5: its top-level cv-qualifiers are not the function's) */
    if (!repeated && !parameter.as_array())
        parameter = parameter.unqualified();
    if (!repeated)
        return TemplateArgument::of_type(parameter);
    TemplateArgument made = TemplateArgument::of_type(*repeated);
    made.expansion = true;
    return made;
}

/* P is a template parameter, with cv-qualifiers perhaps */
bool TemplateRules::deduce_type_parameter(TemplateParameterPosition position,
                                          Type parameter, Type argument,
                                          ScratchFrame<Deduced> &deduced)
{
    /* (an enclosing template's parameter is known here) */
    if (position.depth != depth)
        return true;
    /* (no conversion adds the cv-qualifiers P has and A lacks in
       partial ordering, [temp.deduct.partial]) */
    CvQualifiers required = parameter.qualifiers();
    CvQualifiers has = argument.qualifiers();
    if (ordering && !((required | has) == has))
        return false;
    /* [temp.deduct.type]/1: no T makes a reference type a
       cv-qualified one: `T const` is no `U&` */
    if (argument.as_reference() && required.any())
        return false;
    /* CWG1584: nor a function type */
    if (argument.as_function_type() && required.any())
        return false;
    /* [temp.deduct.call]/4.1: "the deduced A can be more
       cv-qualified than the transformed A": P's cv-qualifiers are
       taken from A's, T is the rest */
    Type t = argument;
    /* (an array's cv-qualifiers are its elements', [basic.type.qualifier]/3:
       T is the array) */
    if (argument.as_array() && parameter.qualifiers().any()) {
        CvQualifiers p = parameter.qualifiers();
        CvQualifiers a = argument.qualifiers();
        t = context.qualified(context.unqualified(argument),
                              {.const_ = a.const_ && !p.const_,
                               .volatile_ = a.volatile_ && !p.volatile_,
                               .space = a.left_space(p)});
    }
    if (!argument.as_array() && !argument.as_reference()) {
        CvQualifiers p = parameter.qualifiers();
        CvQualifiers a = argument.qualifiers();
        /* ([temp.deduct.partial]: no conversion there) */
        if (ordering && !((a | p) == a))
            return false;
        t = argument.unqualified().qualified(
            {.const_ = a.const_ && !p.const_,
             .volatile_ = a.volatile_ && !p.volatile_,
             .restrict_ = a.restrict_ && !p.restrict_,
             .unaligned_ = a.unaligned_ && !p.unaligned_,
             .space = a.left_space(p)});
    }
    return deduce_parameter(position, TemplateArgument::of_type(t), deduced);
}

/* [temp.deduct.type]/8: T T::*, T(T::*)(), T (type::*)(T) and the others */
bool TemplateRules::deduce_member_pointer(MemberPointerType member,
                                          Type argument,
                                          ScratchFrame<Deduced> &deduced)
{
    auto a = argument.as_member_pointer();
    if (!a)
        return false;
    /* (a function type of no parameter of the template's: its
       cv-qualifiers and ref-qualifier too) */
    auto wanted = member.member_type().as_function_type();
    auto given = a->member_type().as_function_type();
    if (wanted && !member.member_type().is_dependent() &&
        (!given || !(wanted->qualifiers() == given->qualifiers())))
        return false;
    /* (/4 of [temp.deduct.call] allows no conversion to a derived
       class's) */
    if (!member.class_type().is_dependent() &&
        member.class_type().unqualified() != a->class_type().unqualified())
        return false;
    return deduce_type(member.class_type(), a->class_type(), deduced) &&
           deduce_type(member.member_type(), a->member_type(), deduced);
}

/* [temp.deduct.type]/8: T[i], i a non-type parameter */
bool TemplateRules::deduce_array(ArrayType array, Type argument,
                                 ScratchFrame<Deduced> &deduced)
{
    auto a = argument.as_array();
    if (!a)
        return false;
    if (!deduce_type(array.element(), a->element(), deduced))
        return false;
    /* [temp.deduct.type]/3: "An array type includes the array element
       type and the value of the array bound",
       which one of no parameter has to be A's */
    if (!array.has_dependent_bound())
        return !a->has_dependent_bound() &&
               array.has_bound() == a->has_bound() &&
               (!array.has_bound() || array.bound() == a->bound());
    /* (in partial ordering A's bound is its own parameter) */
    Type size = Type::fundamental(context.size_type());
    TemplateArgument found;
    if (a->has_dependent_bound())
        found = TemplateArgument::of_expression(size, a->dependent_bound());
    else if (a->has_bound())
        found = context.value_argument(size, ConstantValue::of(a->bound()));
    else
        return true;
    return deduce_value(context.expression(array.dependent_bound()), found,
                        true, deduced);
}

/* [temp.deduct.type]/8 ([ext:clang_bit_int]): _BitInt(i), i a non-type
   parameter, from a _BitInt of the same signedness */
bool TemplateRules::deduce_bit_int(Type parameter, Type argument,
                                   ScratchFrame<Deduced> &deduced)
{
    bool is_unsigned = parameter.bit_int_expression_unsigned();
    Expression width = context.expression(parameter.bit_int_width_expression());
    TemplateArgument found = context.value_argument(
        Type::fundamental(context.size_type()), ConstantValue::of(0));
    if (argument.is_dependent_bit_int()) {
        if (argument.bit_int_expression_unsigned() != is_unsigned)
            return false;
        found = TemplateArgument::of_expression(
            Type::fundamental(context.size_type()),
            argument.bit_int_width_expression());
    } else {
        if (argument.form() != TypeForm::Fundamental ||
            !is_bit_int(argument.fundamental_type()) ||
            bit_int_is_unsigned(argument.fundamental_type()) != is_unsigned)
            return false;
        found = context.value_argument(
            Type::fundamental(context.size_type()),
            ConstantValue::of(bit_int_width(argument.fundamental_type())));
    }
    return deduce_value(width, found, true, deduced);
}

/* [ext:clang_ext_vector_type]: T and N; [ext:gnu_vector_size]: T, whose
   vector's bytes substitution checks */
bool TemplateRules::deduce_vector(VectorType vector, Type argument,
                                  ScratchFrame<Deduced> &deduced)
{
    auto a = argument.as_vector();
    if (!a || a->kind() != vector.kind() || a->has_dependent_size() ||
        !deduce_type(vector.element(), a->element(), deduced))
        return false;
    if (!vector.has_dependent_size())
        return vector.lanes() == a->lanes();
    if (!vector.is_extended())
        return true;
    TemplateArgument found = context.value_argument(
        Type::fundamental(context.size_type()), ConstantValue::of(a->lanes()));
    return deduce_value(context.expression(vector.dependent_size()), found,
                        true, deduced);
}

/* [temp.deduct.type]/8: T(P1, ..., Pn) */
bool TemplateRules::deduce_function_type(FunctionType function, Type argument,
                                         ScratchFrame<Deduced> &deduced)
{
    auto a = argument.as_function_type();
    /* ([temp.deduct.call]/4.2: a call's argument may be noexcept
       where P is not, converted by [conv.fctptr]) */
    if (!a)
        return false;
    FunctionQualifiers expected = function.qualifiers();
    FunctionQualifiers actual = a->qualifiers();
    /* [temp.deduct.type]/8: noexcept(N) deduces N */
    if (expected.dependent_noexcept) {
        Expression condition =
            context.expression(function.dependent_exception());
        if (!actual.dependent_noexcept && condition.is_parameter_alone()) {
            TemplateArgument found =
                context.value_argument(Type::fundamental(FundamentalType::Bool),
                                       ConstantValue::of(actual.non_throwing));
            /* (a noexcept argument converts to an N specified
               false, [temp.deduct.call]/4.2) */
            bool specified =
                condition.template_parameter().depth == depth &&
                deduced[condition.template_parameter().index].explicit_;
            if (!deduce_value(condition, found, true, deduced) &&
                (ordering || !actual.non_throwing || !specified))
                return false;
        }
        expected.dependent_noexcept = false;
        actual.dependent_noexcept = false;
        expected.non_throwing = false;
        actual.non_throwing = false;
    }
    if (!ordering && !expected.non_throwing)
        actual.non_throwing = false;
    if (!(expected == actual))
        return false;
    /* (no conversion makes one function type's return type another's: a member
       of an overload set that differs there is none) */
    if (!function.return_type().is_dependent() &&
        !function.return_type().has_placeholder() &&
        !a->return_type().is_dependent() && !a->return_type().has_placeholder())
        return function.return_type() == a->return_type() &&
               deduce_parameter_types(function, *a, deduced);
    return deduce_type(function.return_type(), a->return_type(), deduced) &&
           deduce_parameter_types(function, *a, deduced);
}

bool TemplateRules::deduce_parameter_types(FunctionType function,
                                           FunctionType a,
                                           ScratchFrame<Deduced> &deduced)
{
    OwnedArray<TemplateArgument> ps;
    OwnedArray<TemplateArgument> as;
    for (Type p : function.parameter_types())
        ps.append(parameter_argument(p));
    for (Type given : a.parameter_types())
        as.append(parameter_argument(given));
    return deduce_list({ps.data(), ps.size()}, {as.data(), as.size()}, deduced);
}

/* [temp.deduct.type]/8: the forms of P a template argument is deduced
   from, matched against A; /5: a non-deduced context (P that does not
   depend, or of a form not deduced from) deduces nothing and fails
   nothing here (the conversion overload resolution checks) */
bool TemplateRules::deduce_type(Type parameter, Type argument,
                                ScratchFrame<Deduced> &deduced)
{
    /* (what a placeholder stands for is matched when all are deduced) */
    if (!parameter.as_array() && parameter.unqualified().is_placeholder())
        return true;
    /* [temp.deduct.partial]: in partial ordering a P that is not
       dependent matches its A alone */
    if (!parameter.is_dependent())
        return !ordering || parameter == argument;
    /* (an array's cv-qualifiers are its elements', [basic.type.qualifier]/3:
       it is no template parameter or class) */
    Type bare_parameter = parameter;
    if (!parameter.as_array())
        bare_parameter = parameter.unqualified();
    Type bare_argument = argument;
    if (!argument.as_array())
        bare_argument = argument.unqualified();
    if (auto position = bare_parameter.as_template_parameter())
        return deduce_type_parameter(*position, parameter, argument, deduced);
    /* (its cv-qualifiers P's too: `const TT<T>` is no `TT<T>`) */
    if (auto written = bare_parameter.as_dependent_specialization()) {
        CvQualifiers a = argument.qualifiers();
        if (!((a | parameter.qualifiers()) == a) && ordering)
            return false;
        /* (an alias template's, kept as written: the type it stands for is
           known with the class's arguments; [impl.clang]: nothing is
           deduced from one) */
        Template of = context.specialization(*written).of();
        if (auto type = specified_alias_type(parameter, deduced))
            return deduce_type(*type, argument, deduced);
        if (!ordering && !of.parameter_position() &&
            of.templated() == DeclarationKind::TypeAlias)
            return true;
        return deduce_specialization(context.specialization(*written),
                                     bare_argument, deduced);
    }
    /* /8: T*, T&, T&&, T[i] */
    if (auto pointer = parameter.as_pointer()) {
        auto a = argument.as_pointer();
        if (!a)
            return false;
        return deduce_type(pointer->pointee(), a->pointee(), deduced);
    }
    if (auto member = parameter.as_member_pointer())
        return deduce_member_pointer(*member, argument, deduced);
    if (auto reference = parameter.as_reference()) {
        auto a = argument.as_reference();
        if (!a || a->is_lvalue() != reference->is_lvalue())
            return false;
        return deduce_type(reference->referred(), a->referred(), deduced);
    }
    if (auto array = parameter.as_array())
        return deduce_array(*array, argument, deduced);
    /* [impl.clang]: _Atomic(T) is a non-deduced context */
    if (bare_parameter.as_atomic() && bare_parameter.is_dependent())
        return true;
    if (bare_parameter.is_dependent_bit_int())
        return deduce_bit_int(bare_parameter, bare_argument, deduced);
    if (auto vector = bare_parameter.as_vector())
        return deduce_vector(*vector, bare_argument, deduced);
    if (auto function = bare_parameter.as_function_type())
        return deduce_function_type(*function, bare_argument, deduced);
    /* /5.1, /5.2: "The nested-name-specifier of a type that was specified
       using a qualified-id" and "The expression of a decltype-specifier"
       are non-deduced contexts (the other forms not deduced from yet
       match nothing in partial ordering) */
    return !ordering || bare_parameter.as_dependent_name() ||
           bare_parameter.as_dependent_decltype() ||
           bare_parameter.as_pack_indexed();
}

/* /5, /7, /9 of one pair of types, `b`'s P deduced from `a`'s `argument` */
bool TemplateRules::type_as_specialized(Type argument, Type p,
                                        ScratchFrame<Deduced> &deduced)
{
    auto p_reference = p.as_reference();
    auto a_reference = argument.as_reference();
    if (p_reference)
        p = p_reference->referred();
    if (a_reference)
        argument = a_reference->referred();
    CvQualifiers p_cv = p.qualifiers();
    CvQualifiers a_cv = argument.qualifiers();
    if (!p.as_array())
        p = p.unqualified();
    if (!argument.as_array())
        argument = argument.unqualified();
    if (!deduce_type(p, argument, deduced))
        return false;
    /* /9: "If, for a given type, the types are identical after the
       transformations above and both P and A were reference types";
       seen from `b` as the argument template, `a`'s type is not at
       least as specialized when `b`'s was an lvalue reference and
       `a`'s was not, or `b`'s is more cv-qualified */
    if (!p_reference || !a_reference || !(p == argument))
        return true;
    if (p_reference->is_lvalue() && !a_reference->is_lvalue())
        return false;
    bool more_cv = (p_cv | a_cv) == p_cv && !(p_cv == a_cv);
    return !more_cv;
}

/* [temp.deduct.partial]/12: "for partial ordering purposes a template
   parameter may remain without a value provided it is not used in the types
   being used for partial ordering. [Note 2: A template parameter used in a
   non-deduced context is considered used.]"; /13: not a pack, which may have
   no element */
bool TemplateRules::used_without_value(
    CheckedSpan<const Type> compared,
    const ScratchFrame<Deduced> &deduced) const
{
    UnexpandedPacks named;
    named.every = true;
    for (Type type : compared)
        unexpanded_packs(context, type, named);
    bool without = false;
    for (UnexpandedPack each : named) {
        if (!each.parameter || each.parameter->depth != depth ||
            each.parameter->index >= deduced.size() || each.parameter->pack)
            continue;
        without = without || !deduced[each.parameter->index].found;
    }
    return without;
}

/*
 * [temp.func.order]/3-/4, [temp.deduct.partial]: whether `a` is at least
 * as specialized as `b` for a call of `count` arguments: `b`'s parameters
 * deduced from `a`'s function parameter types, `a`'s template parameters
 * in them as unique types (their positions, which `b`'s deduction does
 * not bind).  /5, /7: references and then top-level cv-qualifiers are
 * removed from both P and A first.
 */
bool TemplateRules::at_least_as_specialized(Template a, Template b,
                                            uint32_t count, bool reversed)
{
    Optional<Declaration> pa = a.pattern();
    Optional<Declaration> pb = b.pattern();
    if (!pa || !pb || !pa->as_function() || !pb->as_function())
        return false;
    /* /3: "If only one of the function templates M is a non-static member
       function of some class A, M is considered to have a new first
       parameter inserted in its function parameter list"; [impl.clang]:
       not against a static member's, and both when one is reversed */
    bool with_object = reversed || !pa->as_function()->member_of() ||
                       !pb->as_function()->member_of();
    ScratchFrame<Type> as(context.scratch);
    ordered_parameters(a, b, with_object, false, as);
    ScratchFrame<Type> bs(context.scratch);
    ordered_parameters(b, a, with_object, reversed, bs);
    ScratchFrame<Deduced> deduced(context.scratch);
    for (uint32_t i = 0; i < b.parameter_count(); i++)
        deduced.append({});
    Restore<uint16_t> of_b(depth, b.depth());
    Restore<bool> partial(ordering, true);
    /* (the parameters of `count` arguments, a pack one of them) */
    const uint32_t theirs = std::min(as.size(), count);
    /* [temp.deduct.partial]/3.3: "In other contexts the function template's
       function type is used" */
    if (count == whole_type &&
        !type_as_specialized(pa->as_function()->return_type(),
                             pb->as_function()->return_type(), deduced))
        return false;
    /* (of `bs`, from the first) */
    uint32_t compared = 0;
    uint32_t i = 0;
    for (Type parameter : bs) {
        auto repeated = parameter.as_pack_expansion();
        if (!repeated) {
            if (i == theirs)
                break;
            compared++;
            /* [temp.deduct.partial]/8: "if A was transformed from a
               function parameter pack and P is not a parameter pack, type
               deduction fails" */
            if (as[i].as_pack_expansion() ||
                !type_as_specialized(as[i], parameter, deduced))
                return false;
            i++;
            continue;
        }
        /* "Otherwise, using the resulting types P and A, the deduction is
           then done as described in [temp.deduct.type].  If P is a
           function parameter pack, the type A of each remaining parameter
           type of the argument template is compared with the type P of the
           declarator-id of the function parameter pack." */
        PackDeduction pack(*this, TemplateArgument::of_type(*repeated),
                           deduced);
        for (; i < theirs; i++) {
            Type argument = as[i];
            auto also = argument.as_pack_expansion();
            if (also)
                argument = *also;
            pack.begin_element();
            if (!type_as_specialized(argument, *repeated, deduced))
                return false;
            pack.end_element(also.has_value());
        }
        if (!pack.finish())
            return false;
        compared++;
        break;
    }
    ScratchFrame<Type> used(context.scratch);
    if (count == whole_type)
        used.append(pb->as_function()->return_type());
    for (uint32_t k = 0; k < compared; k++)
        used.append(bs[k]);
    return !used_without_value(used.span(), deduced);
}

/* [temp.deduct.partial]/11: "if G has a trailing function parameter pack
   for which F does not have a corresponding parameter, and if F does not
   have a trailing function parameter pack, then F is more specialized
   than G" */
static bool without_trailing_pack(Template f, Template g)
{
    ParameterList fs = f.pattern()->as_function()->parameters();
    ParameterList gs = g.pattern()->as_function()->parameters();
    bool f_pack = false;
    bool g_pack = false;
    for (Parameter parameter : fs)
        f_pack = parameter.type.as_pack_expansion().has_value();
    for (Parameter parameter : gs)
        g_pack = parameter.type.as_pack_expansion().has_value();
    return g_pack && !f_pack && fs.size() < gs.size();
}

/* [temp.func.order]/3: "The type X(M) is “rvalue reference to cv A” if the
   optional ref-qualifier of M is && or if M has no ref-qualifier and the
   positionally-corresponding parameter of the other transformed template has
   rvalue reference type" */
static bool rvalue_object(Function f, Template other)
{
    RefQualifier written = f.parameters().object_qualifiers().ref;
    if (written != RefQualifier::None)
        return written == RefQualifier::Rvalue;
    Function theirs = *other.pattern()->as_function();
    if (theirs.member_of() || theirs.parameters().empty())
        return false;
    auto first = (*theirs.parameters().begin()).type.as_reference();
    return first && !first->is_lvalue();
}

void TemplateRules::ordered_parameters(Template of, Template other,
                                       bool with_object, bool reversed,
                                       ScratchFrame<Type> &types)
{
    Function f = *of.pattern()->as_function();
    auto c = f.object_class();
    if (c && with_object)
        types.append(context.reference_to(
            context.qualified(Type::of_class(*c), f.object_qualifiers()),
            !rvalue_object(f, other)));
    for (Parameter parameter : f.parameters())
        types.append(parameter.type);
    if (!reversed || types.size() != 2)
        return;
    Type first = types[0];
    types.set(0, types[1]);
    types.set(1, first);
}

/* [temp.func.order]/2: "If both deductions succeed, the partial ordering
   selects the more constrained template (if one exists)", of two whose
   template parameters and function parameter types correspond
   ([over.match.best]/2.5's templates "with the same template parameter
   lists and function parameter types", as clang) */
bool TemplateRules::more_specialized(Template a, Template b, uint32_t count,
                                     bool reversed)
{
    ignored_expansion = false;
    bool as_a = at_least_as_specialized(a, b, count, reversed);
    bool a_ignored = ignored_expansion;
    ignored_expansion = false;
    bool as_b = at_least_as_specialized(b, a, count, reversed);
    bool b_ignored = ignored_expansion;
    if (as_a != as_b)
        return as_a;
    if (!as_a)
        return false;
    if (without_trailing_pack(a, b))
        return true;
    if (without_trailing_pack(b, a))
        return false;
    if (a_ignored != b_ignored)
        return b_ignored;
    return more_constrained_alike(a, b, count, reversed);
}

bool TemplateRules::more_constrained_alike(Template a, Template b,
                                           uint32_t count, bool reversed)
{
    ComparedDepths compared(context, a.depth(), b.depth());
    if (equivalent_parameters(a, b) != Equivalence::Same)
        return false;
    /* (of the parameters the call's arguments are for: [temp.func.order]/5;
       [dcl.fct]/5: without their top-level cv-qualifiers) */
    ParameterList pa = a.pattern()->as_function()->parameters();
    ParameterList pb = b.pattern()->as_function()->parameters();
    if (count == whole_type &&
        (pa.size() != pb.size() || pa.variadic() != pb.variadic()))
        return false;
    /* (a member's object parameter beside a non-member's first) */
    bool with_object = reversed || !a.pattern()->as_function()->member_of() ||
                       !b.pattern()->as_function()->member_of();
    ScratchFrame<Type> as(context.scratch);
    ordered_parameters(a, b, with_object, false, as);
    ScratchFrame<Type> bs(context.scratch);
    ordered_parameters(b, a, with_object, reversed, bs);
    for (uint32_t i = 0; i < std::min({as.size(), bs.size(), count}); i++)
        if (equivalent(as[i].unqualified(), bs[i].unqualified()) !=
            Equivalence::Same)
            return false;
    if (a.guide_of() || b.guide_of())
        return ClassDeduction(context).more_constrained(a, b);
    return ConstraintOrder(context).more_constrained(origin(a), origin(b));
}

/* [over.oper]/7, /10 of a specialization, whose template's parameters may
   have been of any type; [impl.clang]: an error where substitution would
   only fail */
Checked TemplateRules::operator_specialization(Function made)
{
    for (Parameter parameter : made.parameters())
        if (parameter.type.is_dependent())
            return done;
    Diagnostics::Reported reported(context);
    return OperatorFunctionRules(context).operator_function(
        made.where(), made.name(), made.parameters(), false, false);
}

/* [temp.spec]/4: "An instantiated template specialization can be either
   implicitly instantiated for a given argument list or be explicitly
   instantiated"; [temp.inst]/1: its declaration first, the pattern's types
   with the arguments in place; [temp.deduct]/8: a type invalid with them
   is a deduction failure, not an error */
Analysed<Optional<Function>> TemplateRules::function_specialization(
    Template of, CheckedSpan<const TemplateArgument> arguments,
    Optional<SpecializationDeclared> own)
{
    /* (`arguments` may lie in a scratch frame, which the substitution
       below moves: copied first, as they are recorded after) */
    OwnedArray<TemplateArgument> copied;
    for (TemplateArgument argument : arguments)
        copied.append(argument);
    CheckedSpan<const TemplateArgument> kept(copied.data(), copied.size());
    Specializations published(context);
    if (auto made = published.find(of, kept)) {
        if (context.watch())
            (*context.watch())
                .uses_answer(made->declaration().index().hashed());
        return made->declaration().as_function();
    }
    KeptAnswer answer(context);
    Function pattern = *of.pattern()->as_function();
    /* (its types may call the template itself) */
    if (Checked room = may_nest(pattern.where()); !room)
        return room.failure();
    Deeper deeper(context.instantiation_depth);
    /* [class.access]/6: the types name members as the template does, a
       friend template defined in a class as one of its members
       ([class.friend]/2) */
    ImmediateAccess immediate(context);
    /* [temp.pre]/6: no template has C linkage, wherever it is used */
    LinkageSpecified linkage(context, false, false);
    Restore<Context::UsedBy> used_by(context.used_by, substituted_use(of));
    Scope used_in = context.scope();
    Optional<Class> of_object;
    if (auto owner = of.scope().owner()) {
        if (pattern.object_class())
            of_object = owner->as_class();
        /* [class.access]/2: a member template's signature names what its
           class's members may */
        if (owner->as_class())
            used_in = of.scope();
    }
    if (auto befriending = pattern.friend_of_instance())
        used_in = befriending->members();
    DeclaratorScope in(context, used_in,
                       object_of_declaration(of_object, pattern));
    Substitution substitution(context, pattern.where(), of.depth(), kept);
    (void)enclose(of, substitution);
    /* [temp.deduct]/7: "The substitution proceeds in lexical order and stops
       when a condition is encountered that causes deduction to fail." */
    Optional<FunctionParameters> parameters;
    if (pattern.parameters().trailing_return()) {
        auto substituted = substitution.parameters(pattern);
        if (!substituted)
            return substituted.failure();
        parameters = *substituted;
        if (!parameters)
            return Optional<Function>();
    }
    auto returns_substituted =
        substitution.type(pattern.declared_return_type());
    if (!returns_substituted)
        return returns_substituted.failure();
    Optional<Type> returns = *returns_substituted;
    /* /8: "Attempting to create a function type in which ... the return type
       is a function type or an array type" */
    if (!returns || returns->as_array() || returns->as_function_type())
        return Optional<Function>();
    if (!parameters) {
        auto substituted = substitution.parameters(pattern);
        if (!substituted)
            return substituted.failure();
        parameters = *substituted;
        if (!parameters)
            return Optional<Function>();
    }
    /* [over.oper]/7 (reported, and the candidate ignored: [impl.clang]) */
    if (pattern.name().is_operator() && !pattern.member_of() &&
        !OperatorFunctionRules::has_class_operand(
            context.parameter_list(*parameters))) {
        context.ill_formed(pattern.where(), "over.oper",
                           "overloaded '{}' must have at least one parameter "
                           "of class or enumeration type",
                           pattern.name());
        return Optional<Function>();
    }
    /* (the substitution may have named the specialization itself and made
       it: one of the arguments is one) */
    if (auto made = published.find(of, kept))
        return made->declaration().as_function();
    /* [temp.expl.spec]/1: an explicit specialization is of the template
       whose type it has; another overload's stays implicitly instantiated */
    if (own && own->parameters &&
        !of_types(*returns, context.parameter_list(*parameters), own->returns,
                  context.parameter_list(*own->parameters)))
        return Optional<Function>();
    /* [temp.spec]/4: the specialization is a function of the template's
       scope that no lookup finds by its name (the template is found);
       inline and constexpr as its template, an explicit specialization's
       as its own declaration ([temp.expl.spec]/14) */
    SpecializationDeclared declared{.constexpr_kind = pattern.constexpr_kind(),
                                    .inline_ = pattern.is_inline()};
    if (own)
        declared = *own;
    Function made = context.declare_hidden_function(
        of.scope(), pattern.where(), pattern.name(), *returns, *parameters,
        declared.constexpr_kind);
    context.specialization_made(made);
    answer.is(made);
    /* [class.access]/1: a member template's specialization has its access */
    if (of.scope().kind() == ScopeKind::Class)
        context.member_accessed(made, Declaration(of).member_access(),
                                Declaration(of).access_written());
    if (pattern.name().is_operator() && !pattern.member_of())
        if (Checked allowed = operator_specialization(made); !allowed) {
            if (allowed.failure().why != Failure::Diagnosed)
                return allowed.failure();
            return Optional<Function>();
        }
    /* ([dcl.constexpr]/1: "implicitly an inline function") */
    if (declared.inline_ || declared.constexpr_kind != ConstexprKind::None)
        made.mark_inline(context);
    if (pattern.has_internal_linkage())
        made.mark_internal(context);
    /* [class.static.mfct]: a static member function template's
       specializations are static members */
    if (pattern.is_static_member())
        made.mark_static_member(context);
    if (pattern.is_constructor())
        made.mark_constructor_specialization(context);
    /* [temp.expl.spec]/14: an explicit specialization is deleted by its own
       definition alone */
    if (!own && pattern.is_deleted())
        made.mark_deleted(context, pattern.deleted_message());
    if (!own && pattern.is_noreturn())
        made.mark_noreturn(context);
    /* [temp.deduct]/8: an explicit-specifier invalid with the arguments
       fails the deduction */
    {
        Diagnostics::Trap trap(context);
        if (Checked explicit_ =
                instantiate_explicit(substitution, pattern, made);
            !explicit_) {
            if (explicit_.failure().why != Failure::Diagnosed || !trap.sprung())
                return explicit_.failure();
            trap.answered();
            return Optional<Function>();
        }
    }
    published.add(of, kept, made);
    if (own)
        published.explicitly(made, Explicitly::Specialized);
    /* ([temp.expl.spec]/14: so the one written in the class template) */
    else if (auto written = class_scope_specialization(*made.specialization());
             written && written->constexpr_kind() != made.constexpr_kind()) {
        made.declare_constexpr(context, written->constexpr_kind());
        if (written->constexpr_kind() != ConstexprKind::None)
            made.mark_inline(context);
    }
    return Optional<Function>(made);
}

} // namespace cplusplus::sema

} // extern "C++"

/*
 * argument-deduction.cpp: [temp.deduct] template argument deduction from
 * a function call ([temp.deduct.call]) and a type ([temp.deduct.type]),
 * and the specialization of a function template it names.
 *
 * The rules are sema1's (sema/template/argument-deduction.cpp:
 * deduce_type, deduce_from_call), restated on sema2's model: a parameter
 * type P of the pattern, of dependent types, against the argument's type
 * A.  Not yet: packs, a template template-parameter, deduction from a
 * function type, a braced list or a base class of A.
 */
#include "templates.h"
#include "constraint-order.h"
#include "../declaration/declarations.h"
#include <string.h>
#include "../../context/specializations.h"

namespace cplusplus::sema2
{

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
    /* [temp.deduct.call]/1: of the parameters a call's arguments match
       (one without an argument would need its default argument) */
    if (arguments.size() > parameters.size() && !parameters.variadic())
        return Optional<Function>();
    if (arguments.size() < parameters.required())
        return Optional<Function>();
    for (TemplateParameter parameter : of.parameters())
        if (parameter.pack)
            return context.not_yet(of.where(), "temp.variadic",
                                   "a call of a variadic function template");
    /* [temp.arg.explicit]/3: "Trailing template arguments that can be
       deduced or obtained from default template-arguments may be omitted
       from the list of explicit template-arguments"; more than the
       parameters is no candidate ([temp.deduct]/2) */
    if (specified.size() > of.parameter_count())
        return Optional<Function>();
    /* (`specified` may lie in a scratch frame below this one, which the
       appends below may move: copied first) */
    OwnedArray<TemplateArgument> given;
    for (TemplateArgument argument : specified)
        given.append(argument);
    /* [temp.deduct]/2: "The specified template arguments must match the
       template parameters in kind (i.e., type, non-type, template)." */
    bool matching = true;
    for (uint32_t i = 0; i < given.size(); i++)
        matching =
            matching && (of.parameter(i).kind == TemplateParameterKind::Type) ==
                            (given[i].kind == TemplateArgumentKind::Type);
    if (!matching)
        return Optional<Function>();
    ScratchFrame<Deduced> deduced(context.scratch);
    for (uint32_t i = 0; i < of.parameter_count(); i++) {
        if (i < given.size())
            deduced.append(
                {.argument = given[i], .found = true, .explicit_ = true});
        else
            deduced.append({});
    }
    depth = of.depth();
    uint32_t i = 0;
    for (Parameter parameter : parameters) {
        /* [temp.deduct.type]/1: nothing is deduced from a default
           argument */
        if (i == arguments.size())
            break;
        /* [temp.arg.explicit]/7: "Implicit conversions will be performed
           on a function argument to convert it to the type of the
           corresponding function parameter if the parameter type contains
           no template-parameters that participate in template argument
           deduction." */
        if (!given.empty() && !participates(parameter.type, deduced)) {
            i++;
            continue;
        }
        if (!deduce_from_argument(parameter.type, arguments[i], deduced))
            return Optional<Function>();
        i++;
    }
    /* [temp.deduct]/5: "When all template arguments have been deduced or
       obtained from default template arguments, all uses of template
       parameters in the template parameter list of the template are
       replaced with the corresponding deduced or default argument
       values"; one neither is a failure (default arguments not yet) */
    return deduced_specialization(of, deduced);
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
    for (TemplateParameter parameter : of.parameters())
        if (parameter.pack)
            return context.not_yet(of.where(), "temp.variadic",
                                   "a variadic conversion function template");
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
    return deduced_specialization(of, deduced);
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
    return as_a && ConstraintOrder(context).more_constrained(a, b);
}

Analysed<Optional<Function>>
TemplateRules::deduced_specialization(Template of,
                                      const ScratchFrame<Deduced> &deduced,
                                      Optional<SpecializationDeclared> own)
{
    ScratchFrame<TemplateArgument> found(context.scratch);
    for (uint32_t k = 0; k < deduced.size(); k++) {
        Deduced d = deduced[k];
        if (d.found) {
            found.append(d.argument);
            continue;
        }
        /* [temp.deduct]/8: "If a substitution results in an invalid type
           or expression, type deduction fails." */
        Diagnostics::Trap trap(context);
        Restore<bool> tried(deducing, true);
        auto given = default_argument(of, k, found.span());
        if (!given && given.failure().why == Failure::Diagnosed &&
            trap.sprung()) {
            trap.answered();
            return Optional<Function>();
        }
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
    if (Optional<Expression> constraint = of.constraint()) {
        auto satisfied =
            constraint_satisfied(*constraint, of, found.span(), of.where());
        if (!satisfied)
            return satisfied.failure();
        if (!*satisfied)
            return Optional<Function>();
    }
    auto valid = obligations_hold(of, deduced, found.span());
    if (!valid)
        return valid.failure();
    if (!*valid)
        return Optional<Function>();
    auto made = function_specialization(of, found.span(), own);
    if (!made)
        return made.failure();
    return *made;
}

/* [temp.deduct]/8: the alias arguments the signature leaves out, with the
   arguments in place; a default template argument's when it is used */
Analysed<bool>
TemplateRules::obligations_hold(Template of,
                                const ScratchFrame<Deduced> &deduced,
                                CheckedSpan<const TemplateArgument> arguments)
{
    /* (a member template of a class template specialization's is its
       pattern's) */
    Template from = of;
    if (auto origin = Declaration(of).instantiated_from())
        if (auto t = origin->as_template())
            from = *t;
    if (from.obligation_count() == 0)
        return true;
    /* (the lists are copied: the substitution moves the scratch frames) */
    OwnedArray<TemplateArgument> copied;
    for (TemplateArgument argument : arguments)
        copied.append(argument);
    OwnedArray<bool> given;
    for (Deduced d : deduced)
        given.append(d.found);
    for (uint32_t i = 0; i < from.obligation_count(); i++) {
        Optional<uint32_t> default_of = from.obligation_default(i);
        if (default_of && given[*default_of])
            continue;
        Substitution substitution(
            context, of.where(), of.depth(),
            CheckedSpan<const TemplateArgument>(copied.data(), copied.size()));
        (void)enclose(of, substitution);
        auto valid = substitution.type(from.obligation(i));
        if (!valid)
            return valid.failure();
        if (!*valid)
            return false;
    }
    return true;
}

Analysed<Optional<Function>> TemplateRules::declared_specialization(
    Template of, Optional<Type> returns, ParameterList declared,
    CheckedSpan<const TemplateArgument> specified,
    Optional<SpecializationDeclared> own)
{
    Optional<Declaration> pattern = of.pattern();
    if (!pattern || !pattern->as_function())
        return Optional<Function>();
    Function function = *pattern->as_function();
    ParameterList parameters = function.parameters();
    if (parameters.size() != declared.size() ||
        parameters.variadic() != declared.variadic() ||
        specified.size() > of.parameter_count())
        return Optional<Function>();
    for (TemplateParameter parameter : of.parameters())
        if (parameter.pack)
            return context.not_yet(of.where(), "temp.variadic",
                                   "a variadic function template's "
                                   "explicit instantiation");
    /* (`specified` may lie in a scratch frame below this one, which the
       appends below may move: copied first) */
    OwnedArray<TemplateArgument> given;
    for (TemplateArgument argument : specified)
        given.append(argument);
    ScratchFrame<Deduced> deduced(context.scratch);
    for (uint32_t i = 0; i < of.parameter_count(); i++) {
        if (i < given.size())
            deduced.append(
                {.argument = given[i], .found = true, .explicit_ = true});
        else
            deduced.append({});
    }
    depth = of.depth();
    /* [temp.deduct.decl]/1: "P is the type of the function template being
       considered as a potential match and A is ... the function type from
       the declaration" (each parameter's type and the return type) */
    ParameterList::Iterator a = declared.begin();
    for (Parameter parameter : parameters) {
        if (!deduce_parameter(parameter.type, (*a).type, deduced))
            return Optional<Function>();
        ++a;
    }
    /* (with every argument known the types are compared below: T&& of an
       lvalue reference T matches it) */
    bool known = true;
    for (Deduced each : deduced)
        known = known && each.found;
    if (returns && !known &&
        !deduce_type(function.return_type(), *returns, deduced))
        return Optional<Function>();
    auto made = deduced_specialization(of, deduced, own);
    if (!made || !*made)
        return made;
    /* [temp.explicit]/6: the two declarations of one entity, of one type
       ([basic.link]) */
    Function f = **made;
    if (returns && !(f.return_type() == *returns))
        return Optional<Function>();
    a = declared.begin();
    for (Parameter parameter : f.parameters()) {
        if (!(parameter.type == (*a).type))
            return Optional<Function>();
        ++a;
    }
    return made;
}

bool TemplateRules::deduce_from_overloads(Type parameter, Expression set,
                                          ScratchFrame<Deduced> &deduced)
{
    for (uint32_t i = 0; i < set.overload_count(); i++)
        if (set.overload(i).as_template())
            return true;
    Type p = parameter;
    if (auto reference = p.as_reference())
        p = reference->referred();
    else if (!p.as_array())
        p = p.unqualified();
    bool to_function = static_cast<bool>(p.as_function_type());
    OwnedArray<Deduced> before;
    for (Deduced d : deduced)
        before.append(d);
    OwnedArray<Deduced> only;
    uint32_t matches = 0;
    for (uint32_t i = 0; i < set.overload_count(); i++) {
        Type a = context.type_of(*set.overload(i).as_function());
        if (!to_function)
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
    return matches != 0;
}

Analysed<Optional<Function>> TemplateRules::addressed_specialization(
    Template of, Optional<FunctionType> target,
    CheckedSpan<const TemplateArgument> specified)
{
    Optional<Declaration> pattern = of.pattern();
    if (!pattern || !pattern->as_function() ||
        specified.size() > of.parameter_count())
        return Optional<Function>();
    /* (`specified` may lie in a scratch frame below) */
    OwnedArray<TemplateArgument> given;
    for (TemplateArgument argument : specified)
        given.append(argument);
    ScratchFrame<Deduced> deduced(context.scratch);
    for (uint32_t i = 0; i < of.parameter_count(); i++) {
        if (i < given.size())
            deduced.append(
                {.argument = given[i], .found = true, .explicit_ = true});
        else
            deduced.append({});
    }
    depth = of.depth();
    if (target) {
        Function function = *pattern->as_function();
        /* /2: "the return type is determined from instantiation of the
           function body" */
        if (function.has_undeduced_return())
            return context.not_yet(function.where(), "temp.deduct.funcaddr",
                                   "the address of a function template of "
                                   "deduced return type");
        ParameterList parameters = function.parameters();
        if (parameters.variadic() != target->is_variadic())
            return Optional<Function>();
        auto given_type = target->parameter_types().begin();
        auto end = target->parameter_types().end();
        for (Parameter parameter : parameters) {
            Type p = parameter.type;
            if (!p.as_array())
                p = p.unqualified();
            if (given_type == end || !deduce_type(p, *given_type, deduced))
                return Optional<Function>();
            ++given_type;
        }
        if (!(given_type == end) ||
            !deduce_type(function.return_type(), target->return_type(),
                         deduced))
            return Optional<Function>();
    }
    return deduced_specialization(of, deduced);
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
    Type p = parameter;
    if (auto reference = p.as_reference())
        p = reference->referred();
    Optional<Type> element;
    if (auto array = p.as_array()) {
        element = array->element();
        if (array->has_dependent_bound()) {
            /* (deduce_type's P[N] of an array of as many elements) */
            Type of = Type::fundamental(FundamentalType::Int);
            if (!element->is_dependent())
                of = *element;
            if (!list.argument_count() ||
                !deduce_bound(*array,
                              context.array_of(of, list.argument_count()),
                              deduced))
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

/* [temp.arg.explicit]/7: whether `parameter` names a template parameter
   that is not specified explicitly (true of a form not looked into) */
bool TemplateRules::participates(Type parameter,
                                 const ScratchFrame<Deduced> &deduced)
{
    if (!parameter.is_dependent())
        return false;
    if (auto array = parameter.as_array())
        return array->has_dependent_bound() ||
               participates(array->element(), deduced);
    Type bare = parameter.unqualified();
    if (auto position = bare.as_template_parameter())
        return position->depth == depth && !deduced[position->index].explicit_;
    if (auto pointer = bare.as_pointer())
        return participates(pointer->pointee(), deduced);
    if (auto reference = bare.as_reference())
        return participates(reference->referred(), deduced);
    if (auto name = bare.as_dependent_name())
        return participates(name->qualifier, deduced);
    if (auto function = bare.as_function_type()) {
        for (Type p : function->parameter_types())
            if (participates(p, deduced))
                return true;
        return participates(function->return_type(), deduced);
    }
    auto written = bare.as_dependent_specialization();
    if (!written)
        return true;
    Specialization of = context.specialization(*written);
    for (uint32_t i = 0; i < of.argument_count(); i++) {
        TemplateArgument argument = of.argument(i);
        if (argument.kind == TemplateArgumentKind::Value)
            continue;
        if (argument.kind == TemplateArgumentKind::Type &&
            !participates(context.bound_type(argument.type), deduced))
            continue;
        if (argument.kind == TemplateArgumentKind::Expression) {
            Expression e = context.expression(*argument.dependent);
            if (e.kind() == ExpressionKind::TemplateParameterValue &&
                (e.template_parameter().depth != depth ||
                 deduced[e.template_parameter().index].explicit_))
                continue;
        }
        return true;
    }
    return false;
}

/* [temp.deduct.type]/10: of a function declaration, a parameter type T&& (a
   forwarding reference) where A's is an lvalue reference is adjusted to be
   T (the function type of [temp.deduct.decl] too) */
bool TemplateRules::deduce_parameter(Type parameter, Type argument,
                                     ScratchFrame<Deduced> &deduced)
{
    auto p = parameter.as_reference();
    auto a = argument.as_reference();
    if (p && a && !p->is_lvalue() && a->is_lvalue() &&
        p->referred().as_template_parameter() &&
        p->referred().qualifiers() == CvQualifiers{})
        return deduce_type(p->referred(), argument, deduced);
    return deduce_type(parameter, argument, deduced);
}

/* [temp.deduct.call]/4.3: whether P, or what it points to, is a dependent
   specialization of a template that a base class of A's class is one of,
   and A's own class is not */
static bool of_base_class(Context &context, Type p, Type a)
{
    if (auto pointer = p.as_pointer())
        if (auto to = a.as_pointer()) {
            p = pointer->pointee();
            a = to->pointee();
        }
    auto written = p.as_dependent_specialization();
    auto c = a.as_class();
    if (!written || !c)
        return false;
    Declaration of = context.specialization(*written).of();
    if (auto own = c->specialization(); own && Declaration(own->of()) == of)
        return false;
    if (!TemplateRules(context).complete(*c))
        return false;
    for (BaseClass base : c->bases()) {
        auto from = base.base.specialization();
        if ((from && Declaration(from->of()) == of) ||
            of_base_class(context, p, Type::of_class(base.base)))
            return true;
    }
    return false;
}

/* [temp.deduct.call]/2-/4: P and A adjusted, then matched */
bool TemplateRules::deduce_from_argument(Type parameter, Expression argument,
                                         ScratchFrame<Deduced> &deduced)
{
    /* [temp.deduct.call]/6: "If the argument is an overload set containing
       one or more function templates, the parameter is treated as a
       non-deduced context.  If the argument is an overload set (not
       containing function templates), trial argument deduction is
       attempted using each of the members of the set.  If deduction
       succeeds for only one of the overload set members, that member is
       used as the argument value for the deduction.  If deduction succeeds
       for more than one member of the overload set the parameter is
       treated as a non-deduced context." */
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
        bool forwarding = !reference->is_lvalue() &&
                          referred.as_template_parameter() &&
                          referred.qualifiers() == CvQualifiers{};
        if (forwarding && argument.category() == ValueCategory::Lvalue)
            a = context.reference_to(a, true);
        p = referred;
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
    if (of_base_class(context, p, a)) {
        (void)context.not_yet(argument.where(), "temp.deduct.call",
                              "a template argument deduced from a base class");
        return false;
    }
    return deduce_type(p, a, deduced);
}

/* [temp.deduct.type]/8, TT<T> and TT<i>: one template argument P of a
   template-id matched against A's: a type by deduce_type, a value equal,
   a non-type parameter alone deduced (each time the same, any other
   expression a non-deduced context, /5.3) */
bool TemplateRules::deduce_argument(TemplateArgument p, TemplateArgument a,
                                    ScratchFrame<Deduced> &deduced)
{
    if (p.kind == TemplateArgumentKind::Type)
        return a.kind == TemplateArgumentKind::Type &&
               deduce_type(context.bound_type(p.type),
                           context.bound_type(a.type), deduced);
    if (p.kind == TemplateArgumentKind::Value)
        return p == a;
    if (p.kind != TemplateArgumentKind::Expression)
        return true;
    Expression e = context.expression(*p.dependent);
    if (e.kind() != ExpressionKind::TemplateParameterValue)
        return true;
    TemplateParameterPosition position = e.template_parameter();
    if (position.depth != depth)
        return true;
    Deduced earlier = deduced[position.index];
    if (earlier.explicit_)
        return true;
    /* (two expressions of the other's parameters are the same argument when
       equivalent, [temp.over.link]/5) */
    if (earlier.found && ordering)
        return equivalent(earlier.argument, a) == Equivalence::Same;
    if (earlier.found)
        return earlier.argument == a;
    deduced.set(position.index, {.argument = a, .found = true});
    return true;
}

/* [temp.deduct.type]/8: the forms of P a template argument is deduced
   from, matched against A; /5: a non-deduced context (P that does not
   depend, or of a form not deduced from) deduces nothing and fails
   nothing here (the conversion overload resolution checks) */
bool TemplateRules::deduce_list(Specialization pattern,
                                CheckedSpan<const TemplateArgument> actual,
                                ScratchFrame<Deduced> &deduced)
{
    uint32_t count = pattern.argument_count();
    bool expands = count && pattern.argument(count - 1).expansion;
    if (expands)
        count--;
    if (actual.size() < count || (!expands && actual.size() != count))
        return false;
    for (uint32_t i = 0; i < count; i++)
        if (!deduce_argument(pattern.argument(i), actual[i], deduced))
            return false;
    if (!expands)
        return true;
    Type expanded = context.bound_type(pattern.argument(count).type);
    auto position = expanded.as_template_parameter();
    if (!position || position->depth != depth)
        return true;
    uint32_t elements = actual.size() - count;
    if (pack_deduced) {
        if (pack.size() != elements)
            return false;
        for (uint32_t i = 0; i < elements; i++)
            if (!(pack[i] == actual[count + i]))
                return false;
        return true;
    }
    for (uint32_t i = 0; i < elements; i++)
        pack.append(actual[count + i]);
    pack_deduced = true;
    deduced.set(
        position->index,
        {.argument = TemplateArgument::of_type(expanded), .found = true});
    return true;
}

/* [temp.deduct.type]/8: T[i], i a non-type parameter */
bool TemplateRules::deduce_bound(ArrayType array, Type argument,
                                 ScratchFrame<Deduced> &deduced)
{
    ArrayType a = *argument.as_array();
    if (!array.has_dependent_bound() || !a.has_bound())
        return true;
    return deduce_count(context.expression(array.dependent_bound()), a.bound(),
                        deduced);
}

/* ... from the array's or [ext:clang_ext_vector_type] vector's `count` */
bool TemplateRules::deduce_count(Expression bound, uint32_t count,
                                 ScratchFrame<Deduced> &deduced)
{
    if (bound.kind() != ExpressionKind::TemplateParameterValue)
        return true;
    TemplateParameterPosition position = bound.template_parameter();
    if (position.depth != depth)
        return true;
    TemplateArgument found = TemplateArgument::of_value(bound.type(), count);
    Deduced earlier = deduced[position.index];
    if (earlier.explicit_)
        return true;
    if (earlier.found)
        return earlier.argument == found;
    deduced.set(position.index, {.argument = found, .found = true});
    return true;
}

bool TemplateRules::deduce_type(Type parameter, Type argument,
                                ScratchFrame<Deduced> &deduced)
{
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
    if (auto position = bare_parameter.as_template_parameter()) {
        /* (an enclosing template's parameter is known here) */
        if (position->depth != depth)
            return true;
        /* (no conversion adds the cv-qualifiers P has and A lacks in
           partial ordering, [temp.deduct.partial]) */
        CvQualifiers required = parameter.qualifiers();
        CvQualifiers has = argument.qualifiers();
        if (ordering && !((required | has) == has))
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
                                   .volatile_ = a.volatile_ && !p.volatile_});
        }
        if (!argument.as_array() && !argument.as_reference()) {
            CvQualifiers p = parameter.qualifiers();
            CvQualifiers a = argument.qualifiers();
            /* ([temp.deduct.partial]: no conversion there) */
            if (ordering && !((a | p) == a))
                return false;
            t = bare_argument.qualified(
                {.const_ = a.const_ && !p.const_,
                 .volatile_ = a.volatile_ && !p.volatile_,
                 .restrict_ = a.restrict_ && !p.restrict_});
        }
        TemplateArgument found = TemplateArgument::of_type(t);
        Deduced earlier = deduced[position->index];
        if (earlier.explicit_)
            return true;
        /* /2: "if a template parameter is used only in non-deduced
           contexts ..."; [temp.deduct.call]/1: each deduction of one
           parameter must give the same argument */
        /* (one array type's dependent bound is as many expressions as it is
           written times: [temp.over.link]/5) */
        if (earlier.found && ordering)
            return equivalent(earlier.argument, found) == Equivalence::Same;
        if (earlier.found)
            return earlier.argument == found;
        deduced.set(position->index, {.argument = found, .found = true});
        return true;
    }
    /* /8: TT<T>, TT<i>: a class template specialization's arguments
       against A's, a specialization of the same template (not yet: A's
       base classes, [temp.deduct.call]/4.3) */
    /* [temp.deduct.type]/5.1: a nested-name-specifier's parameters are not
       deduced; [temp.deduct.partial]/4: such a P "is not used to determine
       the ordering" */
    if (bare_parameter.as_dependent_name() ||
        bare_parameter.as_transformation())
        return true;
    if (auto written = bare_parameter.as_dependent_specialization()) {
        /* [temp.deduct.partial]: A a template's own dependent
           specialization, its arguments the other's transformed types */
        if (auto other = bare_argument.as_dependent_specialization();
            other && ordering) {
            Specialization ps = context.specialization(*written);
            Specialization as = context.specialization(*other);
            if (!(Declaration(as.of()) == Declaration(ps.of())) ||
                as.argument_count() != ps.argument_count())
                return false;
            for (uint32_t i = 0; i < ps.argument_count(); i++) {
                TemplateArgument p = ps.argument(i);
                TemplateArgument a = as.argument(i);
                if (p.kind != TemplateArgumentKind::Type ||
                    a.kind != TemplateArgumentKind::Type)
                    return false;
                if (!deduce_type(context.bound_type(p.type),
                                 context.bound_type(a.type), deduced))
                    return false;
            }
            return true;
        }
        auto a = bare_argument.as_class();
        if (!a)
            return false;
        auto as = a->specialization();
        Specialization ps = context.specialization(*written);
        if (!as || !(Declaration(as->of()) == Declaration(ps.of())))
            return false;
        ScratchFrame<TemplateArgument> actual(context.scratch);
        for (uint32_t i = 0; i < as->argument_count(); i++)
            actual.append(as->argument(i));
        return deduce_list(ps, actual.span(), deduced);
    }
    /* /8: T*, T&, T&&, T[i] */
    if (auto pointer = parameter.as_pointer()) {
        auto a = argument.as_pointer();
        if (!a)
            return false;
        return deduce_type(pointer->pointee(), a->pointee(), deduced);
    }
    /* /8: T T::*, T(T::*)(), T (type::*)(T) and the others */
    if (auto member = parameter.as_member_pointer()) {
        auto a = argument.as_member_pointer();
        if (!a)
            return false;
        return deduce_type(member->class_type(), a->class_type(), deduced) &&
               deduce_type(member->member_type(), a->member_type(), deduced);
    }
    if (auto reference = parameter.as_reference()) {
        auto a = argument.as_reference();
        if (!a || a->is_lvalue() != reference->is_lvalue())
            return false;
        return deduce_type(reference->referred(), a->referred(), deduced);
    }
    if (auto array = parameter.as_array()) {
        auto a = argument.as_array();
        if (!a)
            return false;
        if (!deduce_type(array->element(), a->element(), deduced))
            return false;
        return deduce_bound(*array, argument, deduced);
    }
    /* [ext:clang_ext_vector_type]: T and N; [ext:gnu_vector_size]: T, whose
       vector's bytes substitution checks */
    if (auto vector = bare_parameter.as_vector()) {
        auto a = bare_argument.as_vector();
        if (!a || a->is_extended() != vector->is_extended() ||
            a->has_dependent_size() ||
            !deduce_type(vector->element(), a->element(), deduced))
            return false;
        if (!vector->has_dependent_size())
            return vector->lanes() == a->lanes();
        if (!vector->is_extended())
            return true;
        return deduce_count(context.expression(vector->dependent_size()),
                            a->lanes(), deduced);
    }
    /* /8: T(P1, ..., Pn) */
    if (auto function = bare_parameter.as_function_type()) {
        auto a = bare_argument.as_function_type();
        /* ([temp.deduct.call]/4.2: a call's argument may be noexcept
           where P is not, converted by [conv.fctptr]) */
        if (!a)
            return false;
        FunctionQualifiers expected = function->qualifiers();
        FunctionQualifiers actual = a->qualifiers();
        if (!ordering && !expected.non_throwing)
            actual.non_throwing = false;
        if (!(expected == actual))
            return false;
        if (!deduce_type(function->return_type(), a->return_type(), deduced))
            return false;
        auto given = a->parameter_types().begin();
        auto end = a->parameter_types().end();
        for (Type p : function->parameter_types()) {
            if (given == end || !deduce_type(p, *given, deduced))
                return false;
            /* (no conversion makes one function type's parameter another's:
               a P without template parameters matches its A alone) */
            if (!p.is_dependent() && !(p == *given))
                return false;
            ++given;
        }
        return given == end;
    }
    /* (the forms not deduced from yet match nothing in partial
       ordering) */
    return !ordering;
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
    ordered_parameters(a, with_object, false, as);
    if (count == whole_type)
        as.append(pa->as_function()->return_type());
    ScratchFrame<Type> bs(context.scratch);
    ordered_parameters(b, with_object, reversed, bs);
    if (count == whole_type)
        bs.append(pb->as_function()->return_type());
    ScratchFrame<Deduced> deduced(context.scratch);
    for (uint32_t i = 0; i < b.parameter_count(); i++)
        deduced.append({});
    Restore<uint16_t> of_b(depth, b.depth());
    Restore<bool> partial(ordering, true);
    for (uint32_t i = 0; i < count && i < as.size() && i < bs.size(); i++) {
        if (!type_as_specialized(as[i], bs[i], deduced))
            return false;
    }
    return true;
}

void TemplateRules::ordered_parameters(Template of, bool with_object,
                                       bool reversed, ScratchFrame<Type> &types)
{
    Function f = *of.pattern()->as_function();
    auto c = f.object_class();
    if (c && with_object)
        types.append(context.reference_to(
            context.qualified(Type::of_class(*c), f.object_qualifiers()),
            true));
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
    bool as_a = at_least_as_specialized(a, b, count, reversed);
    bool as_b = at_least_as_specialized(b, a, count, reversed);
    if (as_a != as_b)
        return as_a;
    if (!as_a || !equivalent_parameters(a, b))
        return false;
    ParameterList pa = a.pattern()->as_function()->parameters();
    ParameterList pb = b.pattern()->as_function()->parameters();
    if (pa.size() != pb.size() || pa.variadic() != pb.variadic())
        return false;
    auto other = pb.begin();
    for (Parameter parameter : pa) {
        if (equivalent(parameter.type, (*other).type) != Equivalence::Same)
            return false;
        ++other;
    }
    return ConstraintOrder(context).more_constrained(a, b);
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
    if (auto made = published.find(of, kept))
        return made->declaration().as_function();
    Function pattern = *of.pattern()->as_function();
    Substitution substitution(context, pattern.where(), of.depth(), kept);
    auto returns_substituted =
        substitution.type(pattern.declared_return_type());
    if (!returns_substituted)
        return returns_substituted.failure();
    Optional<Type> returns = *returns_substituted;
    if (!returns)
        return Optional<Function>();
    auto substituted = substitution.parameters(pattern);
    if (!substituted)
        return substituted.failure();
    Optional<FunctionParameters> parameters = *substituted;
    if (!parameters)
        return Optional<Function>();
    /* [over.oper]/7 (reported, and the candidate ignored: [impl.clang]) */
    if (pattern.name().is_operator() && !pattern.member_of() &&
        !DeclarationRules::has_class_operand(
            context.parameter_list(*parameters))) {
        context.ill_formed(pattern.where(), "over.oper",
                           "overloaded '{}' must have at least one parameter "
                           "of class or enumeration type",
                           pattern.name());
        return Optional<Function>();
    }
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
    /* ([dcl.constexpr]/1: "implicitly an inline function") */
    if (declared.inline_ || declared.constexpr_kind != ConstexprKind::None)
        made.mark_inline(context);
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
    if (Checked explicit_ = instantiate_explicit(substitution, pattern, made);
        !explicit_)
        return explicit_.failure();
    published.add(of, kept, made);
    if (own)
        published.explicitly(made, Explicitly::Specialized);
    return Optional<Function>(made);
}

} // namespace cplusplus::sema2

/*
 * overloaded-address.cpp: [over.over], see overloaded-address.h.
 */
module;

#include <stdint.h>

module cplusplus;

import :internal;
import :rules_overload;
import :context;
import :rules_declaration;
import :rules_class;
import :rules_expression;
import :rules_template;

extern "C++" {

namespace cplusplus::sema
{

Optional<FunctionType> OverloadedAddress::function_of(Type target)
{
    Type t = target.without_reference();
    if (auto pointer = t.as_pointer())
        t = pointer->pointee();
    if (auto pointer = t.as_member_pointer())
        t = pointer->member_type();
    return t.as_function_type();
}

bool OverloadedAddress::compatible(Type from, Type to)
{
    auto function = from.as_function_type();
    auto target = to.as_function_type();
    if (!function || !target)
        return false;
    return from == to ||
           (function->is_noexcept() && !target->is_noexcept() &&
            context.pointer_to_throwing(*function) == context.pointer_to(to));
}

void OverloadedAddress::explicit_arguments(Expression set,
                                           OwnedArray<TemplateArgument> *out)
{
    if (auto written = set.overload_arguments())
        for (TemplateArgument argument :
             context.specialization(*written).arguments())
            out->append(argument);
}

void OverloadedAddress::none_chosen(Expression set)
{
    if (!context.watch())
        return;
    for (uint32_t i = 0; i < set.overload_count(); i++) {
        Declaration d = set.overload(i);
        context.uses(d);
        context.uses_brought(d);
    }
}

Analysed<Expression> OverloadedAddress::named(Expression set, Function f)
{
    Declaration entry = f;
    if (auto made = f.specialization())
        entry = made->of();
    context.uses_brought(entry);
    /* [namespace.std]/6: "the behavior of a C++ program is unspecified
       (possibly ill-formed) if it explicitly or implicitly attempts to form a
       pointer to F"; [impl.clang]: ill-formed for those whose calls are no
       calls, after which it goes on with the function; not of a name in an
       unevaluated operand, without & */
    if (!is_question &&
        (set.overload_address() || !context.within.unevaluated) &&
        ExpressionRules::is_library_identity(context, f)) {
        Failed failed =
            ExpressionRules::library_identity_addressed(context, set.where());
        if (context.is_trapping())
            return failed;
    }
    if (f.is_deleted()) {
        Failed failed = context.ill_formed(
            set.where(), "dcl.fct.def.delete",
            "attempt to use a deleted function{}", context.deleted_text(f));
        context.note(f.where(), "'{}' has been explicitly marked deleted here",
                     Declaration(f));
        return failed;
    }
    /* [temp.inst]/4: used, so defined (an ill-formed definition is
       reported once; the name is not, [impl.clang]) */
    if (Checked checked = EnableIfRules(context).addressable(set.where(), f);
        !checked)
        return checked.failure();
    if (Checked defined = TemplateRules(context).use(f, set.where());
        !defined && defined.failure().why != Failure::Diagnosed)
        return defined.failure();
    /* (what names it reads its type) */
    if (auto type = ExpressionRules(context).needed_type(set.where(), f); !type)
        return type.failure();
    if (f.object_class()) {
        if (Checked checked = AccessRules(context).accessible(set.where(), f);
            !checked)
            return checked.failure();
        return ExpressionRules(context).pointer_to(set.where(), f);
    }
    Expression name = new (context) FunctionName(set.where(), f);
    if (!set.overload_address())
        return name;
    return new (context) AddressOf(set.where(), name);
}

Analysed<Optional<Expression>> OverloadedAddress::chosen(Expression set,
                                                         Type target)
{
    using Result = Optional<Expression>;
    Optional<FunctionType> wanted = function_of(target);
    if (!wanted)
        return Result();
    /* /4: "Non-member functions and static member functions match targets of
       function pointer type or reference to function type.  Non-static
       member functions match targets of pointer-to-member-function type" */
    Type wanted_type = target;
    if (auto reference = target.as_reference())
        wanted_type = reference->referred();
    /* (CWG61: object.f names a function, not its address: [impl.clang]) */
    if (set.overloads_of_object() && !target.as_reference()) {
        if (is_question)
            return Result();
        return context.ill_formed(set.where(), "expr.ref",
                                  "cannot create a non-constant pointer to "
                                  "member function");
    }
    bool of_object = wanted_type.as_member_pointer().has_value();
    if (of_object && !set.overload_address())
        return Result();
    /* /2: "a non-template function with type F is selected for the function
       type FT of the target type if F ... is identical to FT"; /5: "all
       function template specializations in the set are eliminated if the
       set also contains a function that is not a function template
       specialization" (one name declares one function of a type, but for
       two namespaces' in one set) */
    /* /5: "All functions with associated constraints that are not satisfied
       are eliminated"; "Any given non-template function F0 is eliminated if
       the set contains a second non-template function that is more
       constrained than F0" */
    OwnedArray<Function> left;
    for (uint32_t i = 0; i < set.overload_count(); i++) {
        auto f = set.overload(i).as_function();
        if (!f || f->object_class().has_value() != of_object)
            continue;
        if (f->has_undeduced_return())
            if (Checked defined = TemplateRules(context).define(*f); !defined)
                return defined.failure();
        /* (each candidate's exception specification, [impl.clang]) */
        auto type = ExpressionRules(context).needed_type(set.where(), *f);
        if (!type)
            return type.failure();
        if (!compatible(*type, wanted->type()))
            continue;
        auto satisfied = TemplateRules(context).satisfies(*f, set.where());
        if (!satisfied)
            return satisfied.failure();
        if (!*satisfied)
            continue;
        /* [ext:gnu_attributes]: it has no address */
        if (f->first_sized_parameter())
            continue;
        if (EnableIfRules::has_conditions(*f)) {
            auto enabled = EnableIfRules(context).always_enabled(*f);
            if (!enabled)
                return enabled.failure();
            if (!*enabled)
                continue;
        }
        /* ([impl.clang]: of two, the one its conditions make better) */
        bool worse = false;
        OwnedArray<Function> kept;
        for (Function other : left) {
            int order = EnableIfRules(context).order(other, *f);
            worse = worse || order > 0;
            if (order >= 0)
                kept.append(other);
        }
        left.resize(0);
        for (Function other : kept)
            left.append(other);
        if (!worse)
            left.append(*f);
    }
    /* /5 (a conversion function template's, chosen by the type named) */
    OwnedArray<Function> ordinary;
    for (Function f : left)
        if (!f.specialization())
            ordinary.append(f);
    if (!ordinary.empty()) {
        left.resize(0);
        for (Function f : ordinary)
            left.append(f);
    }
    auto found =
        ConstraintOrder(context).most_constrained({left.data(), left.size()});
    if (!found && !left.empty()) {
        none_chosen(set);
        return Result();
    }
    if (found) {
        auto made = named(set, *found);
        if (!made)
            return made.failure();
        return Result(*made);
    }
    /* /3: the specialization of each function template deduced from the
       target's type */
    OwnedArray<TemplateArgument> specified;
    explicit_arguments(set, &specified);
    OwnedArray<Function> selected;
    for (uint32_t i = 0; i < set.overload_count(); i++) {
        auto t = set.overload(i).as_template();
        if (!t || !t->pattern() || !t->pattern()->as_function() ||
            t->pattern()->as_function()->object_class().has_value() !=
                of_object)
            continue;
        auto made = TemplateRules(context).addressed_specialization(
            *t, wanted, {specified.data(), specified.size()}, set.where());
        if (!made)
            return made.failure();
        if (!*made)
            continue;
        if (EnableIfRules::has_conditions(**made)) {
            auto enabled = EnableIfRules(context).always_enabled(**made);
            if (!enabled)
                return enabled.failure();
            if (!*enabled)
                continue;
        }
        auto type = ExpressionRules(context).needed_type(set.where(), **made);
        if (!type)
            return type.failure();
        if (compatible(*type, wanted->type()))
            selected.append(**made);
    }
    if (selected.empty()) {
        none_chosen(set);
        return Result();
    }
    /* /5: "Any given function template specialization F1 is eliminated if
       the set contains a second function template specialization whose
       function template is more specialized than the function template of
       F1": the one no other eliminates and that eliminates all others
       (the ordering is transitive, so one pass finds the candidate and a
       second checks it) */
    constexpr uint32_t count = TemplateRules::whole_type;
    TemplateRules templates(context);
    uint32_t best = 0;
    for (uint32_t i = 1; i < selected.size(); i++)
        if (templates.more_specialized(selected[i].specialization()->of(),
                                       selected[best].specialization()->of(),
                                       count))
            best = i;
    for (uint32_t i = 0; i < selected.size(); i++)
        if (i != best && !templates.more_specialized(
                             selected[best].specialization()->of(),
                             selected[i].specialization()->of(), count)) {
            none_chosen(set);
            return Result();
        }
    auto made = named(set, selected[best]);
    if (!made)
        return made.failure();
    return Result(*made);
}

Analysed<Expression> OverloadedAddress::resolved(Expression set, Type target)
{
    /* [dcl.type.auto.deduct]/4: auto is no target that chooses */
    if (target.has_placeholder())
        return without_target(set);
    /* ([dcl.spec.auto]/11: the type of each is asked for) */
    for (uint32_t i = 0; i < set.overload_count(); i++)
        if (auto f = set.overload(i).as_function())
            if (Checked deduced =
                    PlaceholderRules(context).return_deduced(set.where(), *f);
                !deduced)
                return deduced.failure();
    auto found = chosen(set, target);
    if (!found)
        return found.failure();
    if (*found)
        return **found;
    /* ([over.over]/3, Note 3: a target of no function chooses none, and the
       template-id may identify one: (void)&f<int>) */
    if (!function_of(target)) {
        auto single = single_specialization(set);
        if (!single || single->kind() != ExpressionKind::OverloadSet)
            return single;
    }
    /* (clang names the pointee, or the type itself of no function) */
    Type wanted = target.without_reference();
    if (auto pointer = wanted.as_pointer())
        wanted = pointer->pointee();
    if (auto pointer = wanted.as_member_pointer())
        wanted = pointer->member_type();
    Failed failed = context.ill_formed(set.where(), "over.over",
                                       "address of overloaded function '{}' "
                                       "does not match required type '{}'",
                                       set.unresolved_name(), wanted);
    for (uint32_t i = set.overload_count(); i > 0; i--)
        context.note(set.overload(i - 1).where(), "candidate function");
    return failed;
}

Analysed<Expression> OverloadedAddress::alone(Expression set)
{
    /* /3, Note 3: "the template-id is then examined to see whether it
       identifies a single function template specialization.  If it does,
       the template-id is considered to be an lvalue for that function
       template specialization." */
    /* (another template of the set may be the one a target deduces, and a
       pack may be deduced longer by one) */
    if (set.overload_count() != 1)
        return set;
    if (auto t = set.overload(0).as_template(); t && t->first_pack())
        return set;
    return single_specialization(set);
}

Analysed<Expression> OverloadedAddress::without_target(Expression set)
{
    auto single = single_specialization(set);
    if (single && single->kind() == ExpressionKind::OverloadSet)
        single = most_constrained(set);
    if (single && single->kind() == ExpressionKind::OverloadSet)
        single = only_addressable(set);
    if (single && single->kind() == ExpressionKind::OverloadSet)
        return unresolved(set);
    return single;
}

Analysed<Expression> OverloadedAddress::only_addressable(Expression set)
{
    Optional<Function> only;
    for (uint32_t i = 0; i < set.overload_count(); i++) {
        auto f = set.overload(i).as_function();
        if (!f)
            return set;
        /* [ext:gnu_attributes]: it has no address */
        if (f->first_sized_parameter())
            continue;
        auto satisfied = TemplateRules(context).satisfies(*f, set.where());
        if (!satisfied)
            return satisfied.failure();
        if (!*satisfied)
            continue;
        if (EnableIfRules::has_conditions(*f)) {
            auto enabled = EnableIfRules(context).always_enabled(*f);
            if (!enabled)
                return enabled.failure();
            if (!*enabled)
                continue;
        }
        if (only)
            return set;
        only = *f;
    }
    if (!only)
        return set;
    return named(set, *only);
}

/* /2: "If there is no target, all non-template functions named are
   selected"; /5: those whose constraints are not satisfied, and those
   another is more constrained than, are eliminated: the one left */
Analysed<Expression> OverloadedAddress::most_constrained(Expression set)
{
    OwnedArray<Function> left;
    for (uint32_t i = 0; i < set.overload_count(); i++) {
        auto f = set.overload(i).as_function();
        if (!f)
            return set;
        auto satisfied = TemplateRules(context).satisfies(*f, set.where());
        if (!satisfied)
            return satisfied.failure();
        if (!*satisfied)
            continue;
        /* (functions of other types are not ordered) */
        if (!left.empty() && !left[0].parameters().same_types(f->parameters()))
            return set;
        left.append(*f);
    }
    auto best =
        ConstraintOrder(context).most_constrained({left.data(), left.size()});
    if (!best)
        return set;
    return named(set, *best);
}

Analysed<Expression> OverloadedAddress::single_specialization(Expression set)
{
    if (!set.overload_arguments())
        return set;
    OwnedArray<TemplateArgument> specified;
    explicit_arguments(set, &specified);
    Optional<Function> single;
    bool ambiguous = false;
    TemplateRules templates(context);
    for (uint32_t i = 0; i < set.overload_count(); i++) {
        auto t = set.overload(i).as_template();
        if (!t)
            return set;
        auto made = TemplateRules(context).addressed_specialization(
            *t, none_value, {specified.data(), specified.size()}, set.where());
        if (!made)
            return made.failure();
        if (!*made)
            continue;
        /* [over.over]/5: of two that differ by their constraints alone, the
           more constrained */
        constexpr uint32_t whole = TemplateRules::whole_type;
        if (single && templates.more_constrained_alike(
                          single->specialization()->of(), *t, whole, false))
            continue;
        ambiguous =
            single && !templates.more_constrained_alike(
                          *t, single->specialization()->of(), whole, false);
        single = *made;
    }
    if (!single || ambiguous)
        return set;
    return named(set, *single);
}

Analysed<Expression> OverloadedAddress::with_address(Location at,
                                                     Expression set)
{
    if (set.overloads_of_object())
        return context.ill_formed(at, "expr.ref",
                                  "cannot create a non-constant pointer to "
                                  "member function");
    ScratchFrame<Declaration> candidates(context.scratch);
    /* ([expr.unary.op]/4: a pointer to member is of a qualified-id "not
       enclosed in parentheses", which member_address() reads) */
    for (uint32_t i = 0; i < set.overload_count(); i++) {
        auto f = set.overload(i).as_function();
        if (auto t = set.overload(i).as_template(); t && t->pattern())
            f = t->pattern()->as_function();
        if (!f || !f->object_class())
            candidates.append(set.overload(i));
    }
    Optional<Type> arguments;
    if (auto written = set.overload_arguments()) {
        OwnedArray<TemplateArgument> specified;
        explicit_arguments(set, &specified);
        arguments = Specializations(context).written(
            context.specialization(*written).of(),
            {specified.data(), specified.size()});
    }
    return new (context)
        OverloadSetNode(at, candidates.span(), arguments, true,
                        set.is_type_dependent(), set.written_qualifier());
}

Failed OverloadedAddress::unresolved(Expression set)
{
    none_chosen(set);
    Failed failed = context.ill_formed(set.where(), "over.over",
                                       "reference to overloaded function "
                                       "could not be resolved; did you mean "
                                       "to call it?");
    for (uint32_t i = set.overload_count(); i > 0; i--)
        context.note(set.overload(i - 1).where(), "possible target for call");
    return failed;
}

} // namespace cplusplus::sema

} // extern "C++"

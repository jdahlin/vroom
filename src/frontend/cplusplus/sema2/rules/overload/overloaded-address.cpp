/*
 * overloaded-address.cpp: [over.over], see overloaded-address.h.  The
 * selection and its order are sema1's (sema/overload/), restated on
 * sema2's overload sets.
 */
#include "overloaded-address.h"
#include "enable-if.h"
#include "../../context/expression-nodes.h"
#include "../template/templates.h"
#include "../../context/specializations.h"

namespace cplusplus::sema2
{

Optional<FunctionType> OverloadedAddress::function_of(Type target)
{
    Type t = target;
    if (auto reference = t.as_reference())
        t = reference->referred();
    if (auto pointer = t.as_pointer())
        t = pointer->pointee();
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

Analysed<Expression> OverloadedAddress::named(Expression set, Function f)
{
    if (f.is_deleted()) {
        Failed failed = context.ill_formed(set.where(), "dcl.fct.def.delete",
                                           "attempt to use a deleted function");
        context.note(f.where(), "'{}' has been explicitly marked deleted here",
                     Declaration(f));
        return failed;
    }
    /* (a member template of a partial specialization: its class's
       arguments are not kept yet) */
    if (auto specialization = f.specialization())
        if (auto owner = specialization->of().scope().owner())
            if (auto c = owner->as_class(); c && c->specialization())
                if (!c->specialization()->of().pattern())
                    return context.not_yet(set.where(), "temp.class.spec",
                                           "a member template of a partial "
                                           "specialization");
    /* [temp.inst]/4: used, so defined (an ill-formed definition is
       reported once; the name is not, [impl.clang]) */
    if (Checked checked = EnableIfRules(context).addressable(set.where(), f);
        !checked)
        return checked.failure();
    bool first = f.instantiation() == Instantiation::NotBegun;
    if (Checked defined = TemplateRules(context).define(f); !defined) {
        if (defined.failure().why != Failure::Diagnosed)
            return defined.failure();
        if (first)
            context.note(set.where(),
                         "in instantiation of function template "
                         "specialization '{}' requested here",
                         Declaration(f));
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
    /* /2: "a non-template function with type F is selected for the function
       type FT of the target type if F ... is identical to FT"; /5: "all
       function template specializations in the set are eliminated if the
       set also contains a function that is not a function template
       specialization" (one name declares one function of a type, but for
       two namespaces' in one set) */
    Optional<Function> found;
    bool ambiguous = false;
    for (uint32_t i = 0; i < set.overload_count(); i++) {
        auto f = set.overload(i).as_function();
        if (!f || !compatible(context.type_of(*f), wanted->type()))
            continue;
        if (EnableIfRules::has_conditions(*f)) {
            auto enabled = EnableIfRules(context).always_enabled(*f);
            if (!enabled)
                return enabled.failure();
            if (!*enabled)
                continue;
        }
        /* ([impl.clang]: of two, the one its conditions make better) */
        int order = -1;
        if (found)
            order = EnableIfRules(context).order(*found, *f);
        if (order > 0)
            continue;
        ambiguous = order == 0;
        found = f;
    }
    if (ambiguous)
        return Result();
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
        if (!t)
            continue;
        auto made = TemplateRules(context).addressed_specialization(
            *t, wanted, {specified.data(), specified.size()});
        if (!made)
            return made.failure();
        if (*made && EnableIfRules::has_conditions(**made))
            return context.not_yet(set.where(), "over.over",
                                   "the address of a specialization with "
                                   "enable_if conditions");
        if (*made && compatible(context.type_of(**made), wanted->type()))
            selected.append(**made);
    }
    if (selected.empty())
        return Result();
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
                             selected[i].specialization()->of(), count))
            return Result();
    auto made = named(set, selected[best]);
    if (!made)
        return made.failure();
    return Result(*made);
}

Analysed<Expression> OverloadedAddress::resolved(Expression set, Type target)
{
    auto found = chosen(set, target);
    if (!found)
        return found.failure();
    if (*found)
        return **found;
    /* (clang names the pointee, or the type itself of no function) */
    Type wanted = target;
    if (auto reference = wanted.as_reference())
        wanted = reference->referred();
    if (auto pointer = wanted.as_pointer())
        wanted = pointer->pointee();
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
    if (!set.overload_arguments())
        return set;
    OwnedArray<TemplateArgument> specified;
    explicit_arguments(set, &specified);
    Optional<Function> single;
    for (uint32_t i = 0; i < set.overload_count(); i++) {
        auto t = set.overload(i).as_template();
        if (!t)
            return set;
        /* (a pack may be deduced longer by a target) */
        if (t->trailing_pack())
            return set;
        auto made = TemplateRules(context).addressed_specialization(
            *t, none_value, {specified.data(), specified.size()});
        if (!made)
            return made.failure();
        if (*made && single)
            return set;
        if (*made)
            single = *made;
    }
    if (!single)
        return set;
    return named(set, *single);
}

Analysed<Expression> OverloadedAddress::with_address(Location at,
                                                     Expression set)
{
    ScratchFrame<Declaration> candidates(context.scratch);
    for (uint32_t i = 0; i < set.overload_count(); i++)
        candidates.append(set.overload(i));
    Optional<Type> arguments;
    if (auto written = set.overload_arguments()) {
        OwnedArray<TemplateArgument> specified;
        explicit_arguments(set, &specified);
        arguments = Specializations(context).written(
            context.specialization(*written).of(),
            {specified.data(), specified.size()});
    }
    return new (context) OverloadSetNode(at, candidates.span(), arguments, true,
                                         set.is_type_dependent());
}

Failed OverloadedAddress::unresolved(Expression set)
{
    Failed failed = context.ill_formed(set.where(), "over.over",
                                       "reference to overloaded function "
                                       "could not be resolved; did you mean "
                                       "to call it?");
    for (uint32_t i = set.overload_count(); i > 0; i--)
        context.note(set.overload(i - 1).where(), "possible target for call");
    return failed;
}

} // namespace cplusplus::sema2

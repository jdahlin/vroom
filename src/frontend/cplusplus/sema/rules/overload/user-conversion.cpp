/*
 * user-conversion.cpp: [class.conv] user-defined conversions, see
 * user-conversion.h.  Ported from sema/overload/user-defined-conversion.cpp
 * and sema/class/conversion-function.cpp.
 */
module;

#include <stdint.h>

module cplusplus;

import :internal;
import :rules_overload;
import :context;
import :rules_class;
import :rules_declaration;
import :rules_expression;
import :rules_initialization;
import :rules_template;

extern "C++" {

namespace cplusplus::sema
{

Type UserConversionRules::yielded(Context &context, Function f)
{
    Type type = f.return_type().without_reference();
    return context.unqualified(type);
}

bool yields_lvalue(Function f)
{
    auto reference = f.return_type().as_reference();
    return !f.is_constructor() && reference && reference->is_lvalue() &&
           !reference->referred().as_function_type();
}

/* two conversion function templates that convert to one type, of
   template-heads of one length */
static bool same_template_conversion(Declaration a, Declaration b)
{
    auto x = a.as_template();
    auto y = b.as_template();
    if (!x || !y || x->parameter_count() != y->parameter_count())
        return false;
    auto first = x->pattern();
    auto second = y->pattern();
    return first && second && first->as_function() && second->as_function() &&
           first->as_function()->declared_return_type() ==
               second->as_function()->declared_return_type();
}

/* `d` hidden by one of the first `own` of `out`, or there already (through
   a virtual base class, or two base classes) */
static bool is_known(const OwnedArray<Declaration> &out, uint32_t own,
                     Declaration d)
{
    uint32_t i = 0;
    for (Declaration earlier : out) {
        if (earlier == d)
            return true;
        auto f = d.as_function();
        auto mine = earlier.as_function();
        /* [class.member.lookup]/4: a conversion-function-id of the same type
           is the same name */
        if (i < own && f && mine &&
            mine->declared_return_type() == f->declared_return_type())
            return true;
        if (i++ < own && same_template_conversion(earlier, d))
            return true;
    }
    return false;
}

/* [class.member.lookup]/6: a virtual base class's function is hidden along
   every path when a class derived from it, a base of `c` too, declares one
   to the same type */
static void drop_dominated(Class c, OwnedArray<Declaration> &out)
{
    uint32_t kept = 0;
    for (uint32_t i = 0; i < out.size(); i++) {
        auto f = out[i].as_function();
        bool hidden = false;
        if (f) {
            Class owner = *f->scope().owner()->as_class();
            bool one_virtual =
                c.virtual_base(owner) && c.find_base(owner).count == 1;
            for (uint32_t j = 0; one_virtual && !hidden && j < out.size(); j++)
                if (auto other = out[j].as_function(); other && j != i)
                    hidden =
                        other->declared_return_type() ==
                            f->declared_return_type() &&
                        other->scope().owner()->as_class()->derives_from(owner);
        }
        if (!hidden)
            out[kept++] = out[i];
    }
    out.truncate(kept);
}

Checked UserConversionRules::visible(Class c, OwnedArray<Declaration> &out)
{
    BaseConversions known;
    Checked found = visible(c, out, known);
    if (found && c.has_virtual_bases())
        drop_dominated(c, out);
    /* (a unit that does not define the class has it without any: it depends
       on the definition when there is one) */
    if (context.watch() && !out.empty())
        context.uses_defined(c);
    return found;
}

Checked UserConversionRules::visible(Class c, OwnedArray<Declaration> &out,
                                     BaseConversions &known)
{
    if (c.is_closure()) {
        if (Checked declared = LambdaRules(context).declare_conversion(c);
            !declared)
            return declared;
        /* (a generic one's are a template's specializations: functions()) */
        if (auto call = c.closure()->call_operator();
            !call || call->as_template())
            return done;
    }
    for (Declaration d :
         context.lookup_in(c.members(), Name::conversion_function()))
        out.append(d);
    uint32_t own = out.size();
    context.aside(true);
    BaseList bases = c.bases();
    context.aside(false);
    for (BaseClass base : bases) {
        DeclarationIndex index = base.base.index();
        if (known.without.contains(index))
            continue;
        auto run = kept_in(known.runs, index);
        if (!run) {
            OwnedArray<Declaration> inherited;
            if (Checked found = visible(base.base, inherited, known); !found)
                return found;
            if (inherited.empty()) {
                known.without.insert(index);
                continue;
            }
            run = BaseConversions::Run{.first = known.declared.size(),
                                       .count = inherited.size()};
            for (Declaration d : inherited)
                known.declared.append(d);
            known.runs.try_emplace(index, *run);
        }
        for (uint32_t i = 0; i < run->count; i++)
            if (Declaration d = known.declared[run->first + i];
                !is_known(out, own, d))
                out.append(d);
    }
    return done;
}

/* [dcl.spec.auto]/11: the type of `operator auto` is known once it is
   defined */
Checked UserConversionRules::deduced_return(Location at, Function f)
{
    if (!f.has_undeduced_return())
        return done;
    if (Checked defined = TemplateRules(context).define(f); !defined)
        return defined;
    return PlaceholderRules(context).return_deduced(at, f);
}

Analysed<Expression> UserConversionRules::result(Expression a, Function f)
{
    if (Checked deduced = deduced_return(a.where(), f); !deduced)
        return deduced.failure();
    ScratchFrame<Expression> none(context.scratch);
    return new (context) MemberCall(a.where(), f, a, none);
}

/* [over.match.copy]/1.2, [over.match.conv]/1.1: whether what `f` yields rules
   it out for `to` whatever its constraints say, which are then not asked
   ([impl.clang]): a class only from a class, and of an explicit function no
   other arithmetic type */
static bool never_yields(Function f, Type to)
{
    Type yielded = f.return_type().without_reference();
    if (yielded.is_dependent() || f.has_undeduced_return() ||
        yielded.as_class())
        return false;
    Type target = to.without_reference();
    if (target.as_class())
        return true;
    return f.is_explicit() && yielded.is_arithmetic() &&
           target.is_arithmetic() &&
           !(yielded.unqualified() == target.unqualified());
}

/* [over.match.conv]/1.1, [over.match.ref]/1.1, [over.match.copy]/1.2 */
Checked UserConversionRules::functions(Expression a, Type to, Yields yields,
                                       OwnedArray<ViableConversion> &candidates)
{
    auto c = a.type().as_class();
    if (!c)
        return done;
    if (Checked made = TemplateRules(context).complete(*c); !made)
        return made;
    OwnedArray<Declaration> found;
    if (Checked known = visible(*c, found); !known)
        return known;
    if (c->is_closure()) {
        auto made =
            LambdaRules(context).conversion_candidate(a.where(), *c, to);
        if (!made)
            return made.failure();
        if (*made)
            found.append(**made);
    }
    ConversionSequenceRules ranking(context);
    /* [over.best.ics]/4: the second conversion is a standard one */
    ranking.user_defined = false;
    for (Declaration d : found) {
        Optional<Function> f = d.as_function();
        if (auto t = d.as_template()) {
            /* (one never a candidate is not deduced) */
            auto pattern = t->pattern()->as_function();
            if (pattern && ((!direct && pattern->is_explicit()) ||
                            never_yields(*pattern, to)))
                continue;
            auto made = TemplateRules(context).conversion_candidate(*t, to);
            if (!made)
                return made.failure();
            f = *made;
        }
        if (!f || (f->is_explicit() && !direct) || never_yields(*f, to))
            continue;
        /* [over.match.viable]/3 */
        auto satisfied = TemplateRules(context).satisfies(*f, a.where());
        if (!satisfied)
            return satisfied.failure();
        if (!*satisfied)
            continue;
        auto yielded = result(a, *f);
        if (!yielded)
            return yielded.failure();
        Expression result = *yielded;
        Read read(context, result);
        ConversionSequence first = ranking.implicit_object(a, *f);
        if (first.form == ConversionSequence::Form::Bad)
            continue;
        if (EnableIfRules::has_conditions(*f)) {
            auto enabled = EnableIfRules(context).always_enabled(*f);
            if (!enabled)
                return enabled.failure();
            if (!*enabled)
                continue;
        }
        bool lvalue = result.category() == ValueCategory::Lvalue;
        bool function = static_cast<bool>(result.type().as_function_type());
        if ((yields == Yields::Lvalue && !lvalue) ||
            (yields == Yields::Rvalue && lvalue && !function))
            continue;
        auto second = ranking.implicit(result, to);
        if (!second)
            return second.failure();
        if (second->form != ConversionSequence::Form::Standard ||
            (yields != Yields::Value && second->temporary))
            continue;
        /* [over.match.conv]/1.1: an explicit one is a candidate when it
           yields the type "or a type that can be converted to type T with a
           qualification conversion ([conv.qual])" (of a class: itself or one
           derived from it) */
        ConversionKind conversion = second->conversion.operation;
        if (f->is_explicit() && !to.as_class() &&
            conversion != ConversionKind::Identity &&
            conversion != ConversionKind::Qualification)
            continue;
        ConversionSequence after = *second;
        after.source = result.type();
        candidates.append({.function = *f, .first = first, .second = after});
    }
    return done;
}

Analysed<UserConversion>
UserConversionRules::best(const OwnedArray<ViableConversion> &candidates)
{
    struct Order {
        Context &context;
        const OwnedArray<ViableConversion> &candidates;
        bool direct;
        static bool candidate(uint32_t)
        {
            return true;
        }
        Analysed<bool> better(uint32_t a, uint32_t b)
        {
            const ViableConversion &first = candidates[a];
            const ViableConversion &second = candidates[b];
            BetterFunction order(context, 1);
            order.argument(first.first, second.first);
            /* /2.2 (of two conversion functions) */
            bool constructor = first.function.is_constructor();
            if (constructor != second.function.is_constructor()) {
                if (direct)
                    order.constructs(constructor);
            } else if (!constructor) {
                order.result(first.second, second.second);
            }
            return order.better({.function = first.function},
                                {.function = second.function});
        }
    };
    Order order{.context = context, .candidates = candidates, .direct = direct};
    auto choice = best_choice(order, candidates.size());
    if (!choice)
        return choice.failure();
    UserConversion chosen;
    if (!choice->best)
        return chosen;
    const ViableConversion &one = candidates[*choice->best];
    chosen.function = one.function;
    chosen.ambiguous = !choice->unique;
    chosen.second = one.second;
    return chosen;
}

Checked UserConversionRules::to_functions(Expression a,
                                          OwnedArray<Function> &functions)
{
    Class c = *a.type().as_class();
    if (Checked made = TemplateRules(context).complete(c); !made)
        return made.failure();
    OwnedArray<Declaration> found;
    if (Checked known = visible(c, found); !known)
        return known.failure();
    for (Declaration d : found) {
        /* ([impl.clang]: a conversion function template makes none) */
        auto f = d.as_function();
        if (!f || f->is_explicit())
            continue;
        if (Checked deduced = deduced_return(a.where(), *f); !deduced)
            return deduced.failure();
        Type type = yielded(context, *f);
        if (auto pointer = type.as_pointer())
            type = pointer->pointee();
        /* "the optional cv-qualifier-seq is the same cv-qualification as, or
           a greater cv-qualification than, cv" */
        if (type.as_function_type() &&
            ConversionSequenceRules(context).implicit_object(a, *f).form !=
                ConversionSequence::Form::Bad)
            functions.append(*f);
    }
    return done;
}

/* [over.match.copy]/1: "The converting constructors ([class.conv.ctor]) of T
   are candidate functions"; "When the initializer expression has a class type
   "cv S", the non-explicit conversion functions of S and its base classes are
   considered"; for direct-initialization the explicit ones of both, as clang
   implements CWG2327: the conversion function initializes the object, no
   constructor does after it */
Analysed<UserConversion> UserConversionRules::to_class(Expression a, Type to)
{
    OwnedArray<ViableConversion> candidates;
    OneArgument which = OneArgument::Converting;
    if (direct && !by_converting_constructor)
        which = OneArgument::Direct;
    if (Checked found = InitializationRules(
                            context, {.kind = InitializedEntity::Kind::Variable,
                                      .written = {}})
                            .one_argument_constructors(*to.as_class(), a, which,
                                                       candidates);
        !found)
        return found.failure();
    if (Checked found =
            functions(a, to.unqualified(), Yields::Value, candidates);
        !found)
        return found.failure();
    return best(candidates);
}

Analysed<UserConversion> UserConversionRules::to_value(Expression a, Type to)
{
    OwnedArray<ViableConversion> candidates;
    if (Checked found =
            functions(a, to.unqualified(), Yields::Value, candidates);
        !found)
        return found.failure();
    return best(candidates);
}

Analysed<UserConversion> UserConversionRules::to_reference(Expression a,
                                                           ReferenceType to)
{
    OwnedArray<ViableConversion> candidates;
    if (to.is_lvalue()) {
        if (Checked found = functions(a, to.type(), Yields::Lvalue, candidates);
            !found)
            return found.failure();
        if (!candidates.empty())
            return best(candidates);
        CvQualifiers cv = to.referred().qualifiers();
        if (!cv.const_ || cv.volatile_)
            return UserConversion{};
    }
    if (Checked found = functions(a, to.type(), Yields::Rvalue, candidates);
        !found)
        return found.failure();
    return best(candidates);
}

/* [class.conv.fct]/1: the call a.operator T() of the function chosen: its
   access checked ([class.access]/4), its definition instantiated */
Analysed<Expression> UserConversionRules::converted(Expression a, Function f)
{
    Class of = *a.type().as_class();
    if (a.category() == ValueCategory::Prvalue)
        a = new (context) Materialize(a);
    ScratchFrame<Expression> none(context.scratch);
    OverloadResolution resolution(context, a.where(), f.name(), none);
    resolution.implied_object(a);
    resolution.consider(f);
    OverloadResolution::Attempt attempt(resolution);
    if (auto chosen = resolution.best_viable_function(attempt); !chosen)
        return chosen.failure();
    if (Checked checked = AccessRules(context).accessible(a.where(), f, of);
        !checked)
        return checked.failure();
    Class owner = *f.scope().owner()->as_class();
    if (Checked checked = InitializationRules(context).base_conversion(
            a.where(), of, owner, false);
        !checked)
        return checked.failure();
    Expression object = ExpressionRules(context).to_member_class(a, f);
    if (Checked checked =
            EnableIfRules(context).diagnose(a.where(), f, none, object);
        !checked)
        return checked.failure();
    Expression pointer = new (context) AddressOf(a.where(), object);
    Expression call = new (context) MemberCall(a.where(), f, pointer, none);
    if (f.constexpr_kind() != ConstexprKind::Consteval)
        return call;
    return ConstantExpressionRules(context).immediate(a.where(), call, f);
}

Analysed<UserConversionRules::ToIntegral>
UserConversionRules::to_integral(Expression a)
{
    ToIntegral result;
    Class c = *a.type().as_class();
    if (Checked made = TemplateRules(context).complete(c); !made)
        return made.failure();
    OwnedArray<Declaration> found;
    if (Checked known = visible(c, found); !known)
        return known.failure();
    Optional<Type> only;
    for (Declaration d : found) {
        /* ([conv]/5: a template yields no one type) */
        auto f = d.as_function();
        if (!f)
            continue;
        if (Checked deduced = deduced_return(a.where(), *f); !deduced)
            return deduced.failure();
        Type type = yielded(context, *f);
        if (!type.is_integral() && !type.is_enumeration())
            continue;
        if (f->is_explicit()) {
            result.explicit_ = type;
            continue;
        }
        result.several = result.several || (only && !(*only == type));
        only = type;
    }
    if (!only || result.several)
        return result;
    result.explicit_ = none_value;
    auto value = InitializationRules(context).copy_initialize(*only, a);
    if (!value)
        return value.failure();
    result.value = *value;
    return result;
}

} // namespace cplusplus::sema

} // extern "C++"

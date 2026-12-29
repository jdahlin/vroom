/*
 * list-conversion-sequence.cpp: [over.ics.list] the implicit conversion
 * sequence of a braced-init-list, and [over.ics.user] of an argument
 * converted by a constructor, ported from sema/overload/
 * implicit-conversion-sequence.cpp's list_sequence and user_sequence.
 */
module;

#include <stdint.h>

module cplusplus;

import :internal;
import :rules_overload;
import :rules_initialization;
import :context;

extern "C++" {

namespace cplusplus::sema2
{

using Sequence = ConversionSequence;

/* [over.ics.user]/1: "a user-defined conversion sequence consists of an
   initial standard conversion sequence followed by a user-defined
   conversion ([class.conv]) followed by a second standard conversion
   sequence" (by a constructor, an identity) */
static Sequence user_sequence(Type to, Optional<Function> by)
{
    Sequence s;
    s.form = Sequence::Form::User;
    s.target = to;
    s.by = by;
    return s;
}

Analysed<Sequence> ConversionSequenceRules::user(Expression argument, Type to)
{
    UserConversionRules conversions(context, explicit_too);
    /* (the conversion functions alone: no explicit constructor makes the
       object that is copied) */
    conversions.by_converting_constructor = explicit_too;
    if (auto reference = to.as_reference())
        return by_user(conversions.to_reference(argument, *reference));
    if (to.as_class())
        return by_user(conversions.to_class(argument, to));
    return by_user(conversions.to_value(argument, to));
}

Analysed<Sequence>
ConversionSequenceRules::by_user(const Analysed<UserConversion> &chosen)
{
    if (!chosen)
        return chosen.failure();
    if (!chosen->function)
        return Sequence{};
    /* (the second standard conversion sequence, compared when the function is
       the same, [over.ics.rank]/3.3) */
    Sequence s = chosen->second;
    s.form = Sequence::Form::User;
    s.by = chosen->function;
    /* [over.best.ics]/10: "the ambiguous conversion sequence" */
    s.ambiguous = chosen->ambiguous;
    if (s.ambiguous)
        s.by = none_value;
    return s;
}

/* /5, /6: "the worst conversion necessary to convert an element of the list
   to X, or if the initializer list has no elements, the identity
   conversion", of the list to `to` (an array or a std::initializer_list);
   `with_empty`: from {} too */
Analysed<Sequence> ConversionSequenceRules::list_elements(Expression list,
                                                          Type to, Type element,
                                                          bool with_empty)
{
    Sequence worst;
    worst.form = Sequence::Form::Standard;
    worst.target = element;
    /* (an array of unknown bound takes the list's size, and there is no
       array of none) */
    if (auto array = to.as_array();
        array && !array->has_bound() && list.argument_count() == 0)
        return Sequence{};
    if (with_empty) {
        ScratchFrame<Expression> none(context.scratch);
        Expression empty = new (context) BracedListNode(list.where(), none);
        auto sequence = implicit(empty, element);
        if (!sequence || sequence->form == Sequence::Form::Bad)
            return sequence;
        worst = *sequence;
    }
    for (Expression clause : list.arguments()) {
        if (clause.kind() == ExpressionKind::Designated)
            clause = clause.operand();
        auto sequence = implicit(clause, element);
        if (!sequence || sequence->form == Sequence::Form::Bad)
            return sequence;
        if (compare(worst, *sequence) < 0)
            worst = *sequence;
    }
    /* (the element's reference binding is not the parameter's) */
    worst.reference = false;
    worst.target = to;
    worst.to_initializer_list = static_cast<bool>(to.as_class());
    if (auto array = to.as_array()) {
        worst.listed = list.argument_count();
        if (array->has_bound())
            worst.listed = array->bound();
    }
    return worst;
}

/* /2, /7, /8: whether an object of `to` can be initialized from the list:
   it is, the errors dropped and narrowing allowed */
Analysed<Sequence> ConversionSequenceRules::list_object(Expression list,
                                                        Type to)
{
    /* ([over.best.ics]/2: a deleted constructor chosen is a conversion, ill-
       formed when used) */
    if (auto deleted = to.as_class()->default_constructor();
        list.argument_count() == 0 && deleted && deleted->is_deleted() &&
        !deleted->is_explicit() && !to.as_class()->is_aggregate())
        return user_sequence(to, deleted);
    ListConversions &known = context.list_conversions;
    ScopeIndex scope = context.scope().index();
    if (auto found = known.find(list.index(), to.stored(), scope)) {
        if (!found->converts)
            return Sequence{};
        return user_sequence(to, found->by);
    }
    ListConversions::Ranking ranking(known);
    Diagnostics::Trap trap(context);
    InitializationRules initialization(
        context,
        {.kind = InitializedEntity::Kind::Parameter, .place = list.where()});
    initialization.tried = true;
    /* [impl.clang]: an explicit constructor is no candidate here
       ([over.match.list]/1 has it chosen, then ill-formed) */
    initialization.converting = true;
    /* (nothing it finds is used: [basic.def.odr]/8 is of the chosen
       function's own conversions) */
    Deeper unused(context.within.unevaluated);
    auto made = initialization.list_initialize(to, list, false);
    /* (a refusal does not make the list no conversion) */
    if (!made && (made.unsupported() || !trap.sprung()))
        return made.failure();
    if (!made) {
        known.keep(list.index(), to.stored(), scope, {.converts = false});
        return Sequence{};
    }
    Optional<Function> by;
    if (made->kind() == ExpressionKind::Construct)
        by = made->called();
    /* [impl.clang]: {} is no conversion by an explicit default constructor
       ([over.match.list]/1 has it chosen, then ill-formed) */
    if (list.argument_count() == 0 && !to.as_class()->is_aggregate()) {
        auto constructor = by;
        if (!constructor)
            constructor = to.as_class()->default_constructor();
        if (constructor && constructor->is_explicit())
            return Sequence{};
    }
    known.keep(list.index(), to.stored(), scope, {.converts = true, .by = by});
    return user_sequence(to, by);
}

Analysed<Sequence> ConversionSequenceRules::list(Expression list, Type to)
{
    if (Checked made = complete_inspected(list.type(), to, list.where()); !made)
        return made.failure();
    uint32_t count = list.argument_count();
    bool designated = false;
    for (Expression clause : list.arguments())
        designated = designated || clause.kind() == ExpressionKind::Designated;
    Optional<Expression> single;
    if (count == 1 && !designated &&
        list.argument(0).kind() != ExpressionKind::BracedList)
        single = list.argument(0);
    if (auto array = to.as_array()) {
        /* /4 */
        if (single &&
            InitializationRules::initializes_from_string(to, *single)) {
            Sequence identity;
            identity.form = Sequence::Form::Standard;
            identity.target = to;
            return identity;
        }
        /* (/6: "array of N X" of fewer elements than the list's) */
        if (array->has_bound() && count > array->bound())
            return Sequence{};
        return list_elements(list, to, array->element(),
                             array->has_bound() && count < array->bound());
    }
    auto c = to.as_class();
    if (!c) {
        /* /10 */
        if (count > 1 || designated || (count == 1 && !single))
            return Sequence{};
        if (single)
            return standard(*single, to);
        Sequence identity;
        identity.form = Sequence::Form::Standard;
        identity.target = to;
        return identity;
    }
    if (!to.is_complete())
        return Sequence{};
    if (designated && !c->is_aggregate())
        return Sequence{};
    /* /5 */
    InitializationRules initialization(
        context, {.kind = InitializedEntity::Kind::Parameter});
    if (auto element = initialization.initializer_list_element(to)) {
        Restore<bool> allowed(user_defined, true);
        return list_elements(list, to, *element, false);
    }
    /* /3, /7.1: the element's own sequence, of the class or one derived
       from it */
    if (single && (context.unqualified(single->type()) == to ||
                   derived_to_base(single->type(), to)))
        return standard(*single, to);
    if (!user_defined)
        return Sequence{};
    return list_object(list, to);
}

} // namespace cplusplus::sema2

} // extern "C++"

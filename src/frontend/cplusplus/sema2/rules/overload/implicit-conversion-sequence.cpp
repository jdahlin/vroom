/*
 * implicit-conversion-sequence.cpp: [over.best.ics] Implicit conversion
 * sequences, with [over.ics.scs] Standard conversion sequences and
 * [over.ics.ref] Reference binding, and [over.ics.rank] Ranking implicit
 * conversion sequences, ported from sema/overload/
 * implicit-conversion-sequence.cpp and conversion-ranking.cpp.
 *
 * [over.best.ics]/1: "An implicit conversion sequence is a sequence of
 * conversions used to convert an argument in a function call to the type of
 * the corresponding parameter of the function being called."  /9: "If no
 * conversions are required to match an argument to a parameter type, the
 * implicit conversion sequence is the standard conversion sequence
 * consisting of the identity conversion".
 */
#include "../expression/expressions.h"
#include "implicit-conversion-sequence.h"
#include "../class/special-members.h"
#include "../expression/lambda.h"
#include "../initialization/initialization.h"
#include "../template/templates.h"
#include "overloaded-address.h"
#include "../conversion/standard-conversions.h"
#include "../conversion/composite-types.h"
#include "user-conversion.h"

namespace cplusplus::sema2
{

namespace
{

using Sequence = ConversionSequence;

/* no implicit conversion sequence: the candidate is not viable */
constexpr Sequence bad()
{
    return Sequence{};
}

/* -1 when the condition holds of a and not of b, 1 the other way, 0
   otherwise */
int prefer(bool a, bool b)
{
    if (a && !b)
        return -1;
    if (b && !a)
        return 1;
    return 0;
}

/* [over.ics.rank]/2: "a standard conversion sequence is a better
   conversion sequence than a user-defined conversion sequence or an
   ellipsis conversion sequence" */
int form_order(Sequence::Form form)
{
    if (form == Sequence::Form::Standard)
        return 0;
    if (form == Sequence::Form::User)
        return 1;
    return 2;
}

/* cv-qualifiers `a` holds none of which `b` lacks */
bool within(CvQualifiers a, CvQualifiers b)
{
    return a.within(b);
}

bool qualification_converts(Type from, Type to)
{
    Optional<bool> converts = qualification_convertible(from, to);
    return converts && *converts;
}

/* [over.ics.rank]/3.2.5: `a` and `b` differ only in their qualification
   conversion: each makes none but lvalue transformations and a
   qualification adjustment, or both make the same [conv.ptr]/2
   conversion to cv void* or /3 conversion to one base's pointer (types
   that are not similar convert neither way below), one adjusting qualifications after it (a null
   pointer conversion converts to its result type at once: two of them
   differ in that conversion) */
bool qualification_at_most(ConversionKind k)
{
    return k == ConversionKind::Identity || k == ConversionKind::Qualification;
}

bool differ_in_qualification(const Sequence &a, const Sequence &b)
{
    ConversionKind x = a.conversion.operation;
    ConversionKind y = b.conversion.operation;
    if (qualification_at_most(x) && qualification_at_most(y))
        return true;
    return x == y && (x == ConversionKind::PointerToVoid ||
                      x == ConversionKind::DerivedToBase);
}

} // namespace

bool ConversionSequenceRules::function_pointer_convertible(Type from, Type to)
{
    if (auto member = from.as_member_pointer()) {
        auto other = to.as_member_pointer();
        auto function = member->member_type().as_function_type();
        return other && function && function->is_noexcept() &&
               member->class_type() == other->class_type() &&
               context.pointer_to_throwing(*function) ==
                   context.pointer_to(other->member_type());
    }
    auto pointer = from.as_pointer();
    if (!pointer)
        return false;
    auto function = pointer->pointee().as_function_type();
    return function && function->is_noexcept() &&
           context.pointer_to_throwing(*function) == to.unqualified();
}

/* [over.ics.ref]/2: a reference to a pointer that may be bound to a temporary
   is bound to the pointer the argument is converted to; else `to` */
static Type converted_target(Type to)
{
    auto reference = to.as_reference();
    if (reference && reference->referred().as_pointer() &&
        (!reference->is_lvalue() || reference->referred().is_const()))
        return reference->referred();
    return to;
}

/* [temp.inst]/2: a class is completed ("implicitly instantiated") where
   "the completeness of the class type affects the semantics of the
   program": a conversion between two classes (derived to base, through
   pointers or a reference too), to a class (its constructors) or from
   one (its conversion functions).  The same class on both sides (an
   identity), a null pointer converted to a pointer to a class, or a
   pointer to a class converted to void* inspects no class */
Checked ConversionSequenceRules::complete_inspected(Type from, Type to,
                                                    Location at)
{
    to = converted_target(to);
    bool through_pointer = static_cast<bool>(to.as_pointer());
    Optional<Class> target;
    if (auto pointer = to.as_pointer())
        target = pointer->pointee().as_class();
    else if (auto reference = to.as_reference())
        target = reference->referred().as_class();
    else
        target = to.as_class();
    if (auto source = from.as_class(); target && source && *target == *source)
        return done;
    /* (a non-const lvalue reference is bound to no temporary of its class:
       whether the argument is of a derived one is all that is asked) */
    if (auto reference = to.as_reference(); reference &&
                                            reference->is_lvalue() &&
                                            !reference->referred().is_const()) {
        if (auto source = from.as_class())
            return TemplateRules(context).complete(from, at);
        return done;
    }
    Optional<Class> source;
    /* (`from` may be an array, before its decay: no unqualified()) */
    if (!through_pointer)
        source = from.as_class();
    else if (auto pointer = from.as_pointer())
        source = pointer->pointee().as_class();
    if (target && source && *target == *source)
        return done;
    TemplateRules templates(context);
    if (target && (source || !through_pointer))
        if (Checked made = templates.complete(Type::of_class(*target), at);
            !made)
            return made;
    if (source && (target || !through_pointer))
        if (Checked made = templates.complete(Type::of_class(*source), at);
            !made)
            return made;
    return done;
}

Analysed<Sequence> ConversionSequenceRules::implicit(Expression argument,
                                                     Type parameter)
{
    /* [over.over]/1: the function of an overload set the parameter's type
       chooses is the argument */
    if (argument.kind() == ExpressionKind::OverloadSet &&
        !argument.is_type_dependent() && !parameter.is_dependent()) {
        auto of_class = parameter;
        if (auto referred = parameter.as_reference())
            of_class = referred->referred();
        if (of_class.as_class()) {
            if (Checked made = complete_inspected(argument.type(), parameter,
                                                  argument.where());
                !made)
                return made.failure();
            return standard(argument, of_class);
        }
        auto chosen =
            OverloadedAddress::question(context).chosen(argument, parameter);
        if (!chosen)
            return chosen.failure();
        if (!*chosen)
            return bad();
        argument = **chosen;
    }
    /* [over.ics.ref]/3: no non-const lvalue reference binds the temporary a
       conversion to a class makes, whose definition is not needed then */
    if (auto referred = parameter.as_reference();
        referred && referred->is_lvalue() && referred->referred().as_class() &&
        !referred->referred().is_const() && !argument.type().as_class())
        return bad();
    /* [over.best.ics]/4: "user-defined conversion sequences are not
       considered": what the parameter's class has is not asked, only whether
       it is the argument's or a base of it */
    Checked made = done;
    if (!user_defined && argument.kind() != ExpressionKind::BracedList &&
        !converted_target(parameter).as_pointer())
        made =
            TemplateRules(context).complete(argument.type(), argument.where());
    else
        made = complete_inspected(argument.type(), parameter, argument.where());
    if (!made)
        return made.failure();
    if (auto referred = parameter.as_reference())
        return reference(argument, *referred);
    return standard(argument, parameter);
}

/* [over.best.ics]/6: "When the parameter has a class type and the
   argument expression has the same type, the implicit conversion sequence
   is an identity conversion.  When the parameter has a class type and the
   argument expression has a derived class type, the implicit conversion
   sequence is a derived-to-base conversion from the derived class to the
   base class" ([over.ics.scs]/3: of Conversion rank); of another type, a sequence that converts
   to or from a class is user-defined ([over.ics.user]: by a converting
   constructor or a conversion function).  Otherwise it is the standard conversion
   sequence the conversion rules classify ([over.ics.scs]) */
Analysed<Sequence> ConversionSequenceRules::standard(Expression argument,
                                                     Type to)
{
    Sequence s;
    s.form = Sequence::Form::Standard;
    to = context.unqualified(to);
    s.target = to;
    if (argument.kind() == ExpressionKind::BracedList)
        return list(argument, to);
    Type from = argument.type();
    /* (an array: an element of a list's; no conversion makes one) */
    if (to.as_array()) {
        if (context.unqualified(from) == to ||
            InitializationRules::initializes_from_string(to, argument))
            return s;
        return bad();
    }
    if (!from.as_array())
        from = from.unqualified();
    if (from.as_class() || to.as_class()) {
        if (from == to)
            return s;
        if (derived_to_base(from, to)) {
            s.conversion.operation = ConversionKind::DerivedToBase;
            s.conversion.rank = ConversionRank::Conversion;
            return s;
        }
        if (user_defined)
            return user(argument, to);
        return bad();
    }
    auto classified = ConversionRules(context).sequence(argument, to);
    if (!classified)
        return classified.failure();
    if (!*classified)
        return bad();
    s.conversion = **classified;
    return s;
}

/*
 * [over.ics.ref]/1: "When a parameter of reference type binds directly
 * ([dcl.init.ref]) to an argument expression, the implicit conversion
 * sequence is the identity conversion"; /2: "When a parameter of reference
 * type is not bound directly to an argument expression, the conversion
 * sequence is the one required to convert the argument expression to the
 * referenced type according to [over.best.ics]."
 */
Analysed<Sequence> ConversionSequenceRules::reference(Expression argument,
                                                      ReferenceType reference)
{
    if (scalar_imaginary_part(argument))
        return context.not_yet(argument.where(), "ext:gnu_complex",
                               "a reference to __imag__ of a real value");
    Type t1 = reference.referred();
    Type t2 = argument.type();
    bool rvalue_reference = !reference.is_lvalue();
    bool lvalue = argument.category() == ValueCategory::Lvalue;
    CvQualifiers cv1 = t1.qualifiers();
    CvQualifiers cv2 = t2.qualifiers();
    /* a const lvalue reference or an rvalue reference: one that binds to
       an rvalue (or a temporary) */
    bool binds_rvalues = rvalue_reference || (cv1.const_ && !cv1.volatile_);
    /* [dcl.init.ref]/4: reference-related (similar, or T1 a base class of
       T2) and reference-compatible */
    bool related = similar_types(t1, t2);
    bool to_base = !related && derived_to_base(t2, t1);
    related = related || to_base;
    if (related && context.one_of_narrow_pointer(t1, t2))
        return context.not_yet(argument.where(),
                               "ext:microsoft_calling_convention",
                               "a reference to what a __ptr32 pointer points "
                               "to");
    bool compatible = false;
    if (to_base)
        compatible = within(cv2, cv1);
    else
        compatible = reference_compatible(context, t1, t2);
    bool function_lvalue = t2.as_function_type() && lvalue;
    Sequence s;
    /* [over.ics.ref]/1: "If the parameter binds directly to the result of
       applying a conversion function to the argument expression ... a
       derived-to-base conversion" ... "the implicit conversion sequence
       is a derived-to-base conversion": of Conversion rank */
    if (to_base) {
        s.conversion.operation = ConversionKind::DerivedToBase;
        s.conversion.rank = ConversionRank::Conversion;
    }
    if (compatible && ((!rvalue_reference && lvalue) ||
                       (binds_rvalues && (!lvalue || function_lvalue)))) {
        /* [dcl.init.ref]/5.1, /5.3: bound directly (5.3.1: a class
           prvalue after the temporary materialization conversion) */
        s.form = Sequence::Form::Standard;
        s.function_lvalue = function_lvalue;
    } else {
        s = {};
        bool from_list = argument.kind() == ExpressionKind::BracedList;
        /* [dcl.init.list]/3.9: bound to the list's single element when that
           is reference-related, not to a temporary */
        if (from_list && argument.argument_count() == 1) {
            Expression one = argument.argument(0);
            if (one.kind() != ExpressionKind::Designated &&
                one.kind() != ExpressionKind::BracedList &&
                (context.unqualified(t1) == context.unqualified(one.type()) ||
                 derived_to_base(one.type(), t1)))
                return this->reference(one, reference);
        }
        /* /1: "or, if the conversion function returns an entity of a type
           that is a derived class of the parameter type, a derived-to-base
           conversion"; [dcl.init.ref]/5.1.2, /5.3.2 */
        if (!related && !from_list && user_defined && t2.as_class()) {
            auto direct = user(argument, reference.type());
            if (!direct || direct->form != Sequence::Form::Bad)
                return direct;
        }
        if (!binds_rvalues || t1.as_function_type() ||
            (t1.as_array() && !from_list))
            return bad();
        if (related && (!within(cv2, cv1) || (rvalue_reference && lvalue)))
            return bad();
        /* [dcl.init.ref]/5.4.2: "the initializer expression is implicitly
           converted to a prvalue of type "cv1 T1".  The temporary
           materialization conversion is applied and the reference is bound
           to the result." */
        auto converted = standard(argument, t1);
        if (!converted)
            return converted.failure();
        s = *converted;
        if (s.form == Sequence::Form::Bad)
            return s;
        /* /5.4.1: the result of the conversion function initializes the
           reference: an rvalue reference no lvalue (a list's elements are
           converted, not it) */
        if (rvalue_reference && !from_list && s.by && yields_lvalue(*s.by))
            return bad();
        s.temporary = true;
        lvalue = false;
    }
    s.reference = true;
    s.rvalue_reference = rvalue_reference;
    s.binds_rvalue = !lvalue;
    s.target = t1;
    return s;
}

/* [dcl.init.ref]/4: "T1 is a base class of T2": class `to` a base class of
   class `from` */
bool derived_to_base(Type from, Type to)
{
    auto derived = from.as_class();
    auto base = to.as_class();
    return derived && base && derived->derives_from(*base);
}

bool writable_string(Expression argument, Type to)
{
    if (argument.kind() != ExpressionKind::StringLiteral)
        return false;
    auto pointer = to.as_pointer();
    return pointer && !pointer->pointee().as_array() &&
           !pointer->pointee().is_const() &&
           pointer->pointee().unqualified() ==
               argument.type().as_array()->element().unqualified();
}

/* [over.match.funcs]/5: "For non-static member functions declared without
   a ref-qualifier, even if the implicit object parameter is not
   const-qualified, an rvalue can be bound to the parameter as long as in
   all other respects the argument can be converted to the type of the
   implicit object parameter."  The binding is direct when the parameter is
   at least as cv-qualified ([dcl.init.ref]/4): an identity, or of a base
   class a derived-to-base conversion ([over.ics.ref]/1) */
Sequence
ConversionSequenceRules::implicit_object(Expression object, Function function,
                                         Optional<Declaration> introduction)
{
    /* [over.match.funcs]/4: "For static member functions, the implicit
       object parameter is considered to match any object (since if the
       function is selected, the object is discarded)" */
    if (function.is_static_member()) {
        Sequence s;
        s.form = Sequence::Form::Standard;
        s.target = object.type();
        s.static_object = true;
        return s;
    }
    CvQualifiers cv1 = function.object_qualifiers();
    CvQualifiers cv2 = object.type().qualifiers();
    if (!within(cv2, cv1))
        return {};
    /* [dcl.init.ref]/5: an lvalue reference binds an rvalue only when it
       is to const and not volatile, an rvalue reference no lvalue */
    RefQualifier ref = function.ref_qualifier();
    bool rvalue = !object.is_lvalue();
    if (ref == RefQualifier::Rvalue && !rvalue)
        return {};
    if (ref == RefQualifier::Lvalue && rvalue && (!cv1.const_ || cv1.volatile_))
        return {};
    Sequence s;
    s.form = Sequence::Form::Standard;
    s.reference = true;
    s.binds_rvalue = rvalue;
    s.rvalue_reference = ref == RefQualifier::Rvalue;
    s.plain_object = ref == RefQualifier::None;
    s.target = object.type().unqualified().qualified(cv1);
    /* [over.match.funcs]/4: a function a using-declaration brought is
       considered a member of its class, any other of its own (a conversion
       function one of the object's class) */
    auto in = object.type().as_class();
    if (in && !function.name().is_conversion() && function.object_class()) {
        Class of = *function.object_class();
        if (introduction)
            of = *introduction->scope().owner()->as_class();
        if (!(of == *in) && in->derives_from(of)) {
            s.target = Type::of_class(of).qualified(cv1);
            s.conversion.operation = ConversionKind::DerivedToBase;
            s.conversion.rank = ConversionRank::Conversion;
        }
    }
    return s;
}

/* [over.ics.rank]/1: "If conversion sequence S1 is neither better than nor
   worse than conversion sequence S2, S1 and S2 are said to be
   indistinguishable conversion sequences." */
int ConversionSequenceRules::compare(const Sequence &a, const Sequence &b)
{
    /* ([impl.clang]: but better than a surrogate call function's
       user-defined conversion of the object) */
    if ((a.static_object || b.static_object) && a.form == b.form)
        return 0;
    int fa = form_order(a.form);
    int fb = form_order(b.form);
    if (fa != fb)
        return prefer(fa < fb, fb < fa);
    /* /3.1: "L1 converts to std::initializer_list<X> for some X and L2 does
       not", "even if one of the other rules in this paragraph would
       otherwise apply" */
    if (a.to_initializer_list != b.to_initializer_list)
        return prefer(a.to_initializer_list, b.to_initializer_list);
    /* "or, if not that, L1 and L2 convert to arrays of the same element
       type, and either the number of elements n1 initialized by L1 is less
       than the number of elements n2 initialized by L2, or n1 = n2 and L2
       converts to an array of unknown bound and L1 does not" */
    auto xa = a.target.as_array();
    auto xb = b.target.as_array();
    if (a.listed && b.listed && xa && xb &&
        context.unqualified(xa->element()) ==
            context.unqualified(xb->element())) {
        if (*a.listed != *b.listed)
            return prefer(*a.listed < *b.listed, *b.listed < *a.listed);
        if (xa->has_bound() != xb->has_bound())
            return prefer(xa->has_bound(), xb->has_bound());
    }
    if (a.form == Sequence::Form::Standard)
        return compare_standard(a, b);
    /* /3.3: "User-defined conversion sequence U1 is a better conversion
       sequence than another user-defined conversion sequence U2 if they
       contain the same user-defined conversion function or constructor or
       they initialize the same class in an aggregate initialization and in
       either case the second standard conversion sequence of U1 is better
       than the second standard conversion sequence of U2." */
    if (a.form != Sequence::Form::User || a.ambiguous || b.ambiguous ||
        !(a.by == b.by))
        return 0;
    if (!a.by &&
        !(context.unqualified(a.target) == context.unqualified(b.target)))
        return 0;
    return compare_standard(a, b);
}

/* [over.ics.rank]/4.3: "conversion of A* to void* is better than conversion of
   B* to void*"; /4.4: "conversion of B* to A* is better than conversion of C*
   to A*", "binding of an expression of type B to a reference to type A is
   better than binding an expression of type C to a reference to type A",
   "conversion of B::* to C::* is better than conversion of A::* to C::*",
   "conversion of B to A is better than conversion of C to A" (B derived from
   A, C from B): of the results of two conversion functions, to one type */
int ConversionSequenceRules::compare_sources(const Sequence &a,
                                             const Sequence &b)
{
    ConversionKind kind = a.conversion.operation;
    if (!a.source || !b.source || kind != b.conversion.operation)
        return 0;
    Type x = *a.source;
    Type y = *b.source;
    auto mx = x.as_member_pointer();
    auto my = y.as_member_pointer();
    if (kind == ConversionKind::MemberOfBase && mx && my)
        return prefer(derived_to_base(mx->class_type(), my->class_type()),
                      derived_to_base(my->class_type(), mx->class_type()));
    if (kind != ConversionKind::DerivedToBase &&
        kind != ConversionKind::PointerToVoid)
        return 0;
    if (x.as_pointer() && y.as_pointer()) {
        x = x.as_pointer()->pointee();
        y = y.as_pointer()->pointee();
    }
    return prefer(derived_to_base(y, x), derived_to_base(x, y));
}

/*
 * [over.ics.rank]/3.2: "Standard conversion sequence S1 is a better
 * conversion sequence than standard conversion sequence S2 if ..." and /4:
 * "Standard conversion sequences are ordered by their ranks: an Exact Match
 * is a better conversion than a Promotion, which is a better conversion
 * than a Conversion.  Two conversion sequences with the same rank are
 * indistinguishable unless one of the following rules applies".
 */
int ConversionSequenceRules::compare_standard(const Sequence &a,
                                              const Sequence &b)
{
    /* /3.2.1: "S1 is a proper subsequence of S2 (comparing the conversion
       sequences in the canonical form defined by Table 17, excluding any
       Lvalue Transformation; the identity conversion sequence is
       considered to be a subsequence of any non-identity conversion
       sequence)".  [impl.clang] only of two that convert to the same type
       (a reference binding's: the type it refers to), as since CWG2352 one
       may bind directly to a more qualified pointer type; others are told
       apart by /3.2.5 below */
    Type ta = context.unqualified(a.target);
    Type tb = context.unqualified(b.target);
    Type kept = tb;
    if (a.identity())
        kept = ta;
    if (a.identity() != b.identity() &&
        (ta == tb || (!kept.as_pointer() && !kept.as_member_pointer())))
        return prefer(a.identity(), b.identity());
    /* (two pointer conversions to the same cv void*, one with a
       qualification adjustment after it and one without) */
    if (a.conversion.operation == ConversionKind::PointerToVoid &&
        b.conversion.operation == ConversionKind::PointerToVoid && ta == tb &&
        a.conversion.qualification_after != b.conversion.qualification_after)
        return prefer(!a.conversion.qualification_after,
                      !b.conversion.qualification_after);
    /* [conv.fctptr]/1: using a noexcept pointer unchanged is also a
       proper subsequence of converting it to a potentially-throwing one */
    if (a.identity() && !b.identity() && function_pointer_convertible(ta, tb))
        return -1;
    if (b.identity() && !a.identity() && function_pointer_convertible(tb, ta))
        return 1;
    /* /3.2.2: "the rank of S1 is better than the rank of S2, or S1 and S2
       have the same rank and are distinguishable by the rules in the
       paragraph below": /4's, before what follows here */
    ConversionRank ra = a.conversion.rank;
    ConversionRank rb = b.conversion.rank;
    if (ra != rb)
        return prefer(ra < rb, rb < ra);
    /* /4.1: "A conversion that does not convert a pointer or a pointer to
       member to bool is better than one that does." */
    if (a.conversion.pointer_to_bool != b.conversion.pointer_to_bool)
        return prefer(!a.conversion.pointer_to_bool,
                      !b.conversion.pointer_to_bool);
    /* /4.2: "A conversion that promotes an enumeration whose underlying
       type is fixed to its underlying type is better than one that
       promotes to the promoted underlying type, if the two are
       different." (both Promotions, by /3.2.2 above) */
    if (a.conversion.to_fixed_underlying != b.conversion.to_fixed_underlying)
        return prefer(a.conversion.to_fixed_underlying,
                      b.conversion.to_fixed_underlying);
    /* /4.3: "If class B is derived directly or indirectly from class A,
       conversion of B* to A* is better than conversion of B* to void*"
       (of one argument: the same B*) */
    ConversionKind ka = a.conversion.operation;
    ConversionKind kb = b.conversion.operation;
    if (ka == ConversionKind::DerivedToBase &&
        kb == ConversionKind::PointerToVoid && ta.as_pointer())
        return -1;
    if (kb == ConversionKind::DerivedToBase &&
        ka == ConversionKind::PointerToVoid && tb.as_pointer())
        return 1;
    if (int c = compare_sources(a, b))
        return c;
    /* /4.4: "binding of an expression of type C to a reference to type B is
       better than binding an expression of type C to a reference to type A",
       "conversion of C to B is better than conversion of C to A" (B derived
       from A) */
    if (ka == ConversionKind::DerivedToBase &&
        kb == ConversionKind::DerivedToBase && ta.as_class() && tb.as_class())
        if (int c = prefer(derived_to_base(ta, tb), derived_to_base(tb, ta)))
            return c;
    /* /4.4.1: "conversion of C* to B* is better than conversion of C* to
       A*" (B derived from A) */
    if (ka == ConversionKind::DerivedToBase &&
        kb == ConversionKind::DerivedToBase && ta.as_pointer() &&
        tb.as_pointer() && !(ta == tb)) {
        Type pa = ta.as_pointer()->pointee().unqualified();
        Type pb = tb.as_pointer()->pointee().unqualified();
        if (int c = prefer(derived_to_base(pa, pb), derived_to_base(pb, pa)))
            return c;
    }
    /* /4.4.3: "conversion of A::* to B::* is better than conversion of
       A::* to C::*" (C derived from B) */
    auto ma = ta.as_member_pointer();
    auto mb = tb.as_member_pointer();
    if (ka == ConversionKind::MemberOfBase &&
        kb == ConversionKind::MemberOfBase && ma && mb)
        if (int c = prefer(derived_to_base(mb->class_type(), ma->class_type()),
                           derived_to_base(ma->class_type(), mb->class_type())))
            return c;
    if (a.reference && b.reference) {
        /* /3.2.3: "S1 and S2 include reference bindings ([dcl.init.ref])
           and neither refers to an implicit object parameter of a
           non-static member function declared without a ref-qualifier, and
           S1 binds an rvalue reference to an rvalue and S2 binds an lvalue
           reference" */
        bool plain = a.plain_object || b.plain_object;
        int c = prefer(!plain && a.rvalue_reference && a.binds_rvalue &&
                           !b.rvalue_reference,
                       !plain && b.rvalue_reference && b.binds_rvalue &&
                           !a.rvalue_reference);
        if (c)
            return c;
        /* /3.2.4: "S1 and S2 include reference bindings and S1 binds an
           lvalue reference to an lvalue of function type and S2 binds an
           rvalue reference to an lvalue of function type" */
        c = prefer(a.function_lvalue && b.function_lvalue &&
                       !a.rvalue_reference && b.rvalue_reference,
                   a.function_lvalue && b.function_lvalue &&
                       !b.rvalue_reference && a.rvalue_reference);
        if (c)
            return c;
    }
    /* /3.2.5: "S1 and S2 differ only in their qualification conversion
       ([conv.qual]) and yield similar types T1 and T2, respectively, where
       T1 can be converted to T2 by a qualification conversion" (types
       that are not similar convert neither way) */
    if (!(ta == tb) && (ta.as_pointer() || ta.as_member_pointer()) &&
        differ_in_qualification(a, b)) {
        int c = prefer(qualification_converts(ta, tb),
                       qualification_converts(tb, ta));
        if (c)
            return c;
        /* [ext:microsoft_unaligned]: types apart only by __unaligned
           convert both ways; [impl.clang] the identity is better */
        if (a.identity() != b.identity())
            return prefer(a.identity(), b.identity());
    }
    /* /3.2.6: "S1 and S2 include reference bindings, and the types to
       which the references refer are the same type except for top-level
       cv-qualifiers, and the type to which the reference initialized by
       S2 refers is more cv-qualified than the type to which the reference
       initialized by S1 refers" */
    if (a.reference && b.reference && ta == tb) {
        CvQualifiers x = a.target.qualifiers();
        CvQualifiers y = b.target.qualifiers();
        int c = prefer(within(x, y) && !within(y, x),
                       within(y, x) && !within(x, y));
        if (c)
            return c;
    }
    /* [impl.clang]: of two conversions of vectors, one between vectors of
       the same lanes is better */
    if (a.conversion.operation == ConversionKind::VectorBits &&
        b.conversion.operation == ConversionKind::VectorBits &&
        a.conversion.compatible_vectors != b.conversion.compatible_vectors)
        return prefer(a.conversion.compatible_vectors,
                      b.conversion.compatible_vectors);
    return 0;
}

} // namespace cplusplus::sema2

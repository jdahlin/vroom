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
 *
 * Of the model's types: what a class type needs (derived-to-base, a
 * user-defined conversion, [over.ics.user]) is refused, and there are no
 * enumerations, member pointers or list-initialization sequences yet.
 */
#include "implicit-conversion-sequence.h"
#include "../conversion/standard-conversions.h"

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
    return 2;
}

/* cv-qualifiers `a` holds none of which `b` lacks */
bool within(CvQualifiers a, CvQualifiers b)
{
    return (!a.const_ || b.const_) && (!a.volatile_ || b.volatile_);
}

bool qualification_converts(Type from, Type to)
{
    Optional<bool> converts = qualification_convertible(from, to);
    return converts && *converts;
}

} // namespace

bool ConversionSequenceRules::function_pointer_convertible(Type from, Type to)
{
    auto pointer = from.as_pointer();
    if (!pointer)
        return false;
    auto function = pointer->pointee().as_function_type();
    return function && function->is_noexcept() &&
           context.pointer_to_throwing(*function) == to.unqualified();
}

Analysed<Sequence> ConversionSequenceRules::implicit(Expression argument,
                                                     Type parameter)
{
    if (auto referred = parameter.as_reference())
        return reference(argument, *referred);
    return standard(argument, parameter);
}

/*
 * [over.ics.scs]/1: "Table 17 summarizes the conversions defined in [conv]
 * and partitions them into four disjoint categories: Lvalue Transformation,
 * Qualification Adjustment, Promotion, and Conversion."  /3: "Each
 * conversion in Table 17 also has an associated rank (Exact Match,
 * Promotion, or Conversion). ... If that sequence contains a Conversion, the
 * sequence has Conversion rank; otherwise, if it contains a Promotion, the
 * sequence has Promotion rank; otherwise, the sequence has Exact Match
 * rank."
 */
Analysed<Sequence> ConversionSequenceRules::standard(Expression argument,
                                                     Type to)
{
    Sequence s;
    s.form = Sequence::Form::Standard;
    to = to.unqualified();
    s.target = to;
    /* the Lvalue Transformations ([conv.array], [conv.func]); [conv.lval]
       drops the cv-qualifiers of a non-class type */
    Type from = argument.type().unqualified();
    if (auto array = from.as_array())
        from = context.pointer_to(array->element());
    else if (from.as_function_type())
        from = context.pointer_to(argument.type());
    /* [over.best.ics]/6: a class's identity and derived-to-base
       conversions; [over.ics.user]: a user-defined conversion */
    if (from.as_class() || to.as_class())
        return context.not_yet(argument.where(), "over.best.ics",
                               "an implicit conversion sequence of a class "
                               "type");
    if (from == to)
        return s;
    s.identity = false;
    s.rank = ConversionRank::Conversion;
    if ((from.is_arithmetic() || from.is_enumeration()) &&
        (to.is_arithmetic() || to.is_enumeration())) {
        /* [conv.prom]: the integral promotions (an unscoped enumeration's
           among them, /3 and /4); [conv.fpprom]/1: "A prvalue of type float
           can be converted to a prvalue of type double."  Every other
           arithmetic conversion is a Conversion ([conv.integral],
           [conv.double], [conv.fpint], [conv.bool]); the conversion rules
           decide which applies, as initialization asks them */
        auto kind = ConversionRules(context).arithmetic_kind(argument, to);
        if (!kind)
            return kind.failure();
        if (!*kind)
            return bad();
        if (**kind == ConversionKind::IntegralPromotion ||
            **kind == ConversionKind::FloatingPromotion)
            s.rank = ConversionRank::Promotion;
        if (auto enumeration = from.as_enumeration())
            s.to_fixed_underlying =
                s.rank == ConversionRank::Promotion &&
                enumeration->has_fixed_underlying_type() &&
                to.fundamental_type() == enumeration->underlying_type();
        return s;
    }
    if (to == Type::fundamental(FundamentalType::Bool)) {
        /* [conv.bool]/1: "A prvalue of arithmetic, unscoped enumeration,
           pointer, or pointer-to-member type can be converted to a prvalue
           of type bool."  std::nullptr_t converts to bool only in a
           direct-initialization ([dcl.init]/17.8), and a parameter is
           copy-initialized */
        if (!from.as_pointer())
            return bad();
        s.pointer_to_bool = true;
        return s;
    }
    if (to == Type::fundamental(FundamentalType::StdNullptrT)) {
        /* [conv.ptr]/1: "A null pointer constant of integral type can be
           converted to a prvalue of type std::nullptr_t." */
        if (argument.is_null_pointer_constant())
            return s;
        return bad();
    }
    if (to.as_pointer())
        return pointer(argument, from, to, s);
    return bad();
}

/* [conv.ptr], [conv.qual], [conv.fctptr]: `from`, the argument's type
   after the lvalue transformations, to the pointer type `to` */
Analysed<Sequence> ConversionSequenceRules::pointer(Expression argument,
                                                    Type from, Type to,
                                                    Sequence s)
{
    /* [conv.ptr]/1: "A null pointer constant can be converted to a pointer
       type; the result is the null pointer value of that type" */
    if (argument.is_null_pointer_constant())
        return s;
    auto source = from.as_pointer();
    if (!source)
        return bad();
    /* [conv.qual]/3: a qualification conversion: Qualification Adjustment,
       of Exact Match rank */
    Optional<bool> qualified = qualification_convertible(from, to);
    if (!qualified)
        return context.not_yet(argument.where(), "conv.qual",
                               "a qualification conversion through an array");
    if (*qualified) {
        s.rank = ConversionRank::ExactMatch;
        return s;
    }
    /* [conv.fctptr]: a function pointer conversion, of Exact Match rank
       ([over.ics.scs] Table 19) */
    if (function_pointer_convertible(from, to)) {
        s.rank = ConversionRank::ExactMatch;
        return s;
    }
    Type pointee = source->pointee();
    Type target_pointee = to.as_pointer()->pointee();
    /* [conv.ptr]/2: "A prvalue of type "pointer to cv T", where T is an
       object type, can be converted to a prvalue of type "pointer to cv
       void"" (then a qualification conversion) */
    if (target_pointee.is_void() && !pointee.as_function_type()) {
        CvQualifiers cv1 = pointee.qualifiers();
        CvQualifiers cv2 = target_pointee.qualifiers();
        if (!within(cv1, cv2))
            return bad();
        s.to_void_pointer = true;
        s.qualification_after = !within(cv2, cv1);
        return s;
    }
    /* [conv.ptr]/3: "A prvalue of type "pointer to cv D", where D is a
       complete class type, can be converted to a prvalue of type "pointer
       to cv B", where B is a base class of D." */
    if (pointee.as_class() && target_pointee.as_class())
        return context.not_yet(argument.where(), "conv.ptr",
                               "a conversion of pointers to classes");
    return bad();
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
    Type t1 = reference.referred();
    Type t2 = argument.type();
    if (t1.as_class() || t2.as_class())
        return context.not_yet(argument.where(), "over.ics.ref",
                               "binding a reference to a class type");
    if (t1.as_array() || t2.as_array())
        return context.not_yet(argument.where(), "dcl.init.ref",
                               "binding a reference to an array");
    bool rvalue_reference = !reference.is_lvalue();
    bool lvalue = argument.category() == ValueCategory::Lvalue;
    CvQualifiers cv1 = t1.qualifiers();
    CvQualifiers cv2 = t2.qualifiers();
    /* a const lvalue reference or an rvalue reference: one that binds to
       an rvalue (or a temporary) */
    bool binds_rvalues = rvalue_reference || (cv1.const_ && !cv1.volatile_);
    /* [dcl.init.ref]/4: reference-related and reference-compatible (of
       the model's types: the same type but for cv) */
    bool related = t1.unqualified() == t2.unqualified();
    bool compatible = related && within(cv2, cv1);
    bool function_lvalue = t2.as_function_type() && lvalue;
    Sequence s;
    if (compatible && ((!rvalue_reference && lvalue) ||
                       (binds_rvalues && (!lvalue || function_lvalue)))) {
        /* [dcl.init.ref]/5.1, /5.3: bound directly */
        s.form = Sequence::Form::Standard;
        s.function_lvalue = function_lvalue;
    } else {
        if (!binds_rvalues || t1.as_function_type())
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
        if (s.form != Sequence::Form::Standard)
            return s;
        lvalue = false;
    }
    s.reference = true;
    s.rvalue_reference = rvalue_reference;
    s.binds_rvalue = !lvalue;
    s.target = t1;
    return s;
}

/* [over.match.funcs]/5: "For non-static member functions declared without
   a ref-qualifier, even if the implicit object parameter is not
   const-qualified, an rvalue can be bound to the parameter as long as in
   all other respects the argument can be converted to the type of the
   implicit object parameter."  Of the same class (none has a base yet), the
   binding is direct when the parameter is at least as cv-qualified
   ([dcl.init.ref]/4), and an identity ([over.ics.ref]/1) */
Sequence ConversionSequenceRules::implicit_object(Expression object,
                                                  Function function)
{
    CvQualifiers cv1 = function.object_qualifiers();
    CvQualifiers cv2 = object.type().qualifiers();
    if (!within(cv2, cv1))
        return {};
    Sequence s;
    s.form = Sequence::Form::Standard;
    s.reference = true;
    s.binds_rvalue = object.category() == ValueCategory::Prvalue;
    s.target = object.type().unqualified().qualified(cv1);
    return s;
}

/* [over.ics.rank]/1: "If conversion sequence S1 is neither better than nor
   worse than conversion sequence S2, S1 and S2 are said to be
   indistinguishable conversion sequences." */
int ConversionSequenceRules::compare(const Sequence &a, const Sequence &b)
{
    int fa = form_order(a.form);
    int fb = form_order(b.form);
    if (fa != fb)
        return prefer(fa < fb, fb < fa);
    if (a.form != Sequence::Form::Standard)
        return 0;
    return compare_standard(a, b);
}

/*
 * [over.ics.rank]/3.2: "Standard conversion sequence S1 is a better
 * conversion sequence than standard conversion sequence S2 if ..." and /4:
 * "Standard conversion sequences are ordered by their ranks: an Exact Match
 * is a better conversion than a Promotion, which is a better conversion
 * than a Conversion.  Two conversion sequences with the same rank are
 * indistinguishable unless one of the following rules applies".  (The
 * rules of enumerations, /4.2, and of derived classes, /4.3 and /4.4,
 * have nothing to order in the model yet.)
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
    Type ta = a.target.unqualified();
    Type tb = b.target.unqualified();
    Type kept = tb;
    if (a.identity)
        kept = ta;
    if (a.identity != b.identity && (ta == tb || !kept.as_pointer()))
        return prefer(a.identity, b.identity);
    /* (two pointer conversions to the same cv void*, one with a
       qualification adjustment after it and one without) */
    if (a.to_void_pointer && b.to_void_pointer && ta == tb &&
        a.qualification_after != b.qualification_after)
        return prefer(!a.qualification_after, !b.qualification_after);
    /* [conv.fctptr]/1: using a noexcept pointer unchanged is also a
       proper subsequence of converting it to a potentially-throwing one */
    if (a.identity && !b.identity && function_pointer_convertible(ta, tb))
        return -1;
    if (b.identity && !a.identity && function_pointer_convertible(tb, ta))
        return 1;
    /* /3.2.2: "the rank of S1 is better than the rank of S2" */
    if (a.rank != b.rank)
        return prefer(a.rank < b.rank, b.rank < a.rank);
    if (a.reference && b.reference) {
        /* /3.2.3: "S1 and S2 include reference bindings ([dcl.init.ref])
           and neither refers to an implicit object parameter of a
           non-static member function declared without a ref-qualifier, and
           S1 binds an rvalue reference to an rvalue and S2 binds an lvalue
           reference" */
        int c =
            prefer(a.rvalue_reference && a.binds_rvalue && !b.rvalue_reference,
                   b.rvalue_reference && b.binds_rvalue && !a.rvalue_reference);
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
    if (!(ta == tb) && ta.as_pointer()) {
        int c = prefer(qualification_converts(ta, tb),
                       qualification_converts(tb, ta));
        if (c)
            return c;
    }
    /* /3.2.6: "S1 and S2 include reference bindings, and the types to
       which the references refer are the same type except for top-level
       cv-qualifiers, and the type to which the reference initialized by
       S2 refers is more cv-qualified than the type to which the reference
       initialized by S1 refers" (no reference to an array is bound yet,
       whose cv-qualifiers would be its elements') */
    if (a.reference && b.reference && ta == tb) {
        CvQualifiers x = a.target.qualifiers();
        CvQualifiers y = b.target.qualifiers();
        int c = prefer(within(x, y) && !within(y, x),
                       within(y, x) && !within(x, y));
        if (c)
            return c;
    }
    /* /4.1: "A conversion that does not convert a pointer or a pointer to
       member to bool is better than one that does." */
    if (a.pointer_to_bool != b.pointer_to_bool)
        return prefer(!a.pointer_to_bool, !b.pointer_to_bool);
    /* /4.2: "A conversion that promotes an enumeration whose underlying
       type is fixed to its underlying type is better than one that
       promotes to the promoted underlying type, if the two are
       different." (both Promotions, by /3.2.2 above) */
    if (a.to_fixed_underlying != b.to_fixed_underlying)
        return prefer(a.to_fixed_underlying, b.to_fixed_underlying);
    return 0;
}

} // namespace cplusplus::sema2

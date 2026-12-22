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
 * Of the model's types: a class converts only to itself (it has no bases,
 * converting constructors or conversion functions yet, which are refused
 * where they are declared), and there are no member pointers or
 * list-initialization sequences yet.
 */
#include "implicit-conversion-sequence.h"
#include "../../context/restore.h"
#include "../template/templates.h"
#include "overloaded-address.h"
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
    if (form == Sequence::Form::UserDefined)
        return 1;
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

/* [over.ics.rank]/3.2.5: `a` and `b` differ only in their qualification
   conversion: each makes none but lvalue transformations and a
   qualification adjustment, or both make the same [conv.ptr]/2
   conversion to cv void*, one adjusting qualifications after it (a null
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
    return x == ConversionKind::PointerToVoid &&
           y == ConversionKind::PointerToVoid;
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

/* [temp.inst]/2: a class is completed ("implicitly instantiated") where
   "the completeness of the class type affects the semantics of the
   program": a conversion between two classes (derived to base, through
   pointers or a reference too), to a class (its constructors) or from
   one (its conversion functions).  The same class on both sides (an
   identity), a null pointer converted to a pointer to a class, or a
   pointer to a class converted to void* inspects no class */
Checked ConversionSequenceRules::complete_inspected(Type from, Type to)
{
    bool through_pointer = static_cast<bool>(to.as_pointer());
    Optional<Class> target;
    if (auto pointer = to.as_pointer())
        target = pointer->pointee().as_class();
    else if (auto reference = to.as_reference())
        target = reference->referred().as_class();
    else
        target = to.as_class();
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
        if (Checked made = templates.complete(*target); !made)
            return made;
    if (source && (target || !through_pointer))
        if (Checked made = templates.complete(*source); !made)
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
            if (Checked made = complete_inspected(argument.type(), parameter);
                !made)
                return made.failure();
            return to_class(argument, of_class.unqualified());
        }
        auto chosen = OverloadedAddress(context).chosen(argument, parameter);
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
    if (Checked made = complete_inspected(argument.type(), parameter); !made)
        return made.failure();
    if (auto referred = parameter.as_reference())
        return reference(argument, *referred);
    return standard(argument, parameter);
}

/* [over.ics.user]: `argument` converted to class `to` by a converting
   constructor ([class.conv.ctor]): none when no constructor of one
   argument takes it by a standard conversion sequence ([over.best.ics]/4) */
Analysed<Sequence> ConversionSequenceRules::to_class(Expression argument,
                                                     Type to)
{
    if (by_constructor)
        return bad();
    Restore<bool> nested(by_constructor, true);
    Class c = *to.as_class();
    bool possible = false;
    for (Declaration d : c.members()) {
        Optional<Function> f = d.as_function();
        if (auto t = d.as_template())
            if (auto pattern = t->pattern())
                f = pattern->as_function();
        if (!f || !f->is_constructor() || f->is_explicit() ||
            f->parameters().required() > 1)
            continue;
        ParameterList parameters = f->parameters();
        if (d.as_template() || parameters.variadic()) {
            possible = true;
            continue;
        }
        if (parameters.empty())
            continue;
        auto sequence = implicit(argument, (*parameters.begin()).type);
        if (!sequence)
            return sequence;
        possible = possible || sequence->form != Sequence::Form::Bad;
    }
    if (!possible)
        return bad();
    Sequence s;
    s.form = Sequence::Form::UserDefined;
    s.target = to;
    return s;
}

/* [over.best.ics]/6: "When the parameter has a class type and the
   argument expression has the same type, the implicit conversion sequence
   is an identity conversion.  When the parameter has a class type and the
   argument expression has a derived class type, the implicit conversion
   sequence is a derived-to-base conversion from the derived class to the
   base class" ([over.ics.scs]/3: of Conversion rank); of another type, a sequence that converts
   to a class is user-defined ([over.ics.user]: by a converting
   constructor, not ranked yet; sema2 declares no conversion function, so
   none converts from one).  Otherwise it is the standard conversion
   sequence the conversion rules classify ([over.ics.scs]) */
Analysed<Sequence> ConversionSequenceRules::standard(Expression argument,
                                                     Type to)
{
    Sequence s;
    s.form = Sequence::Form::Standard;
    to = to.unqualified();
    s.target = to;
    Type from = argument.type();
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
        if (to.as_class())
            return to_class(argument, to);
        return bad();
    }
    if (writable_string(argument, to))
        return context.not_yet(argument.where(), "conv.qual",
                               "a string-literal converted to a pointer to "
                               "a non-const character");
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
    Type t1 = reference.referred();
    Type t2 = argument.type();
    /* [dcl.init.ref]/5.1: bound directly (an array's so far only to the
       same type) */
    if (t1.as_array() && t1 == t2 && reference.is_lvalue() &&
        argument.is_lvalue()) {
        Sequence identity;
        identity.form = Sequence::Form::Standard;
        identity.reference = true;
        identity.target = t1;
        return identity;
    }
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
    /* [dcl.init.ref]/4: reference-related and reference-compatible (the
       same type but for cv, or T1 a base class of T2) */
    bool related = t1.unqualified() == t2.unqualified();
    bool to_base = !related && derived_to_base(t2, t1);
    related = related || to_base;
    bool compatible = related && within(cv2, cv1);
    /* (a function that does not throw is one that may) */
    if (!related && t1.as_function_type() && t2.as_function_type())
        compatible = OverloadedAddress(context).compatible(t2, t1);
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
        /* [dcl.init.ref]/5.4.1: a class's temporary would be made by a
           user-defined conversion, which the model's classes have none
           of */
        if (!binds_rvalues || t1.as_function_type())
            return bad();
        /* (/5.4.4: of a reference-related type, nothing is converted) */
        if (t1.as_class() && !related)
            return to_class(argument, t1);
        if (t1.as_class())
            return bad();
        if (t2.as_class())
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
    return pointer && !pointer->pointee().is_const() &&
           pointer->pointee().unqualified() ==
               argument.type().as_array()->element().unqualified();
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
    /* [over.match.funcs]/4: "For static member functions, the implicit
       object parameter is considered to match any object (since if the
       function is selected, the object is discarded)" */
    if (function.is_static_member()) {
        Sequence s;
        s.form = Sequence::Form::Standard;
        s.target = object.type();
        return s;
    }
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
    if (a.identity())
        kept = ta;
    if (a.identity() != b.identity() && (ta == tb || !kept.as_pointer()))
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
    /* /3.2.2: "the rank of S1 is better than the rank of S2" */
    ConversionRank ra = a.conversion.rank;
    ConversionRank rb = b.conversion.rank;
    if (ra != rb)
        return prefer(ra < rb, rb < ra);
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
    if (!(ta == tb) && ta.as_pointer() && differ_in_qualification(a, b)) {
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
    /* /4.4.1: "conversion of C* to B* is better than conversion of C* to
       A*" (B derived from A) */
    if (ka == ConversionKind::DerivedToBase &&
        kb == ConversionKind::DerivedToBase && ta.as_pointer() &&
        tb.as_pointer() && !(ta == tb)) {
        Type pa = ta.as_pointer()->pointee().unqualified();
        Type pb = tb.as_pointer()->pointee().unqualified();
        return prefer(derived_to_base(pa, pb), derived_to_base(pb, pa));
    }
    /* /4.4.2: "binding of an expression of type C to a reference to type B
       is better than binding an expression of type C to a reference to type
       A"; /4.4.5: "conversion of C to B is better than conversion of C to
       A" */
    if (ka == ConversionKind::DerivedToBase && ka == kb && ta.as_class() &&
        tb.as_class() && !(ta == tb))
        return prefer(derived_to_base(ta, tb), derived_to_base(tb, ta));
    return 0;
}

} // namespace cplusplus::sema2

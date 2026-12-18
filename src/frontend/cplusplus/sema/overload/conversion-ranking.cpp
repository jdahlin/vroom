/*
 * conversion-ranking.cpp: [over.ics.rank] Ranking implicit conversion
 * sequences.
 *
 * [over.ics.rank]/1: "This subclause defines a partial ordering of implicit
 * conversion sequences based on the relationships better conversion
 * sequence and better conversion.  If an implicit conversion sequence S1 is
 * defined by these rules to be a better conversion sequence than S2, then it
 * is also the case that S2 is a worse conversion sequence than S1.  If
 * conversion sequence S1 is neither better than nor worse than conversion
 * sequence S2, S1 and S2 are said to be indistinguishable conversion
 * sequences."
 *
 * List-initialization sequences (/3.1) are not formed: an argument that is
 * a braced-init-list is not analysed with more than one candidate.
 */
#include "../../cplusplus-internal.h"
#include "frontend/cplusplus/sema.h"

namespace cplusplus
{

namespace
{

using Sequence = SemanticAnalysis::ConversionSequence;

/* [over.ics.rank]/2: "a standard conversion sequence is a better
   conversion sequence than a user-defined conversion sequence or an
   ellipsis conversion sequence, and a user-defined conversion sequence is
   a better conversion sequence than an ellipsis conversion sequence" */
int form_order(Sequence::Form f)
{
    switch (f) {
    case Sequence::Form::Standard:
        return 0;
    case Sequence::Form::UserDefined:
        return 1;
    default:
        return 2;
    }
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

} // namespace

int SemanticAnalysis::compare_conversions(const ConversionSequence &a,
                                          const ConversionSequence &b) const
{
    /* [over.match.funcs]/4: a static member function's implicit object
       parameter matches any object, and is no better or worse */
    if (a.any_object || b.any_object)
        return 0;
    /* [over.ics.rank]/3.1.1: "List-initialization sequence L1 is a better
       conversion sequence than list-initialization sequence L2 if L1
       converts to std::initializer_list<X> for some X and L2 does not" */
    if (a.from_list && b.from_list &&
        a.to_initializer_list != b.to_initializer_list)
        return prefer(a.to_initializer_list, b.to_initializer_list);
    /* /3.1.2: "L1 and L2 convert to arrays of the same element type, and
       either the number of elements n1 initialized by L1 is less than the
       number of elements n2 initialized by L2, or n1 = n2 and L2 converts
       to an array of unknown bound and L1 does not, even if one of the
       other rules in this paragraph would otherwise apply" */
    if (a.to_array && b.to_array && a.list_array.unqualified() &&
        b.list_array.unqualified()) {
        const struct Type &x = type_table[a.list_array.unqualified()];
        const struct Type &y = type_table[b.list_array.unqualified()];
        if (x.operand == y.operand) {
            uint64_t n1 = a.list_elements, n2 = b.list_elements;
            if (x.bound_known)
                n1 = x.bound;
            if (y.bound_known)
                n2 = y.bound;
            if (n1 != n2)
                return prefer(n1 < n2, n2 < n1);
            if (x.bound_known != y.bound_known)
                return prefer(x.bound_known, y.bound_known);
        }
    }
    int fa = form_order(a.kind), fb = form_order(b.kind);
    if (fa != fb)
        return prefer(fa < fb, fb < fa);
    if (a.kind == Sequence::Form::UserDefined) {
        /* /3.3: "User-defined conversion sequence U1 is a better conversion
           sequence than another user-defined conversion sequence U2 if they
           contain the same user-defined conversion function or constructor
           ... and the second standard conversion sequence of U1 is better
           than the second standard conversion sequence of U2."  The second
           of a converting constructor's is the identity (a reference
           binding's, reference_sequence's) */
        /* (/3.3 too: "or they initialize the same class in an aggregate
           initialization": a braced list that calls no constructor) */
        bool same_aggregate = a.from_list && b.from_list && !a.function &&
                              !b.function &&
                              a.target.unqualified() == b.target.unqualified();
        /* (a constructor template specialized by a closure type of the
           list's lambda, made once per candidate's probe: the same
           constructor template, the same list) */
        bool same_list_template = false;
        if (a.from_list && b.from_list && a.function && b.function &&
            a.function != b.function) {
            InstantiationRef made_a = entity_table[a.function].instantiation;
            InstantiationRef made_b = entity_table[b.function].instantiation;
            same_list_template = made_a && made_b &&
                                 instantiations[made_a].template_entity ==
                                     instantiations[made_b].template_entity;
        }
        if ((!same_aggregate && !same_list_template &&
             (!a.function || a.function != b.function)) ||
            a.ambiguous || b.ambiguous)
            return 0;
        return compare_standard_conversions(a, b);
    }
    if (a.kind != Sequence::Form::Standard)
        return 0;
    return compare_standard_conversions(a, b);
}

/*
 * [over.ics.rank]/3.2: "Standard conversion sequence S1 is a better
 * conversion sequence than standard conversion sequence S2 if ..." and /4:
 * "Standard conversion sequences are ordered by their ranks: an Exact Match
 * is a better conversion than a Promotion, which is a better conversion
 * than a Conversion.  Two conversion sequences with the same rank are
 * indistinguishable unless one of the following rules applies".
 */
int SemanticAnalysis::compare_standard_conversions(
    const ConversionSequence &a, const ConversionSequence &b) const
{
    /* /3.2.1: "S1 is a proper subsequence of S2 (comparing the conversion
       sequences in the canonical form defined by Table 17, excluding any
       Lvalue Transformation; the identity conversion sequence is
       considered to be a subsequence of any non-identity conversion
       sequence)".  [impl.clang] only of two that convert to the same type
       (a reference binding's: the type it refers to), as since CWG2352 one
       may bind directly to a more qualified pointer type; others are told
       apart by /3.2.5 below.  An identity that is no such pointer
       (const int (&)[2] against const int * for an int[2]) is a
       subsequence whatever the other converts to */
    QualifiedType ta = QualifiedType::make(a.target.unqualified(), cv_none);
    QualifiedType tb = QualifiedType::make(b.target.unqualified(), cv_none);
    QualifiedType kept = tb;
    if (a.identity)
        kept = ta;
    bool qualified_pointer = is_pointer(kept) || is_member_pointer(kept);
    if (a.identity != b.identity && (ta == tb || !qualified_pointer))
        return prefer(a.identity, b.identity);
    /* (two pointer conversions to the same cv void*, one with a
       qualification adjustment after it and one without: the other's is
       a proper subsequence of it, overload-call.cpp's const X0* against
       X0* to const void*) */
    if (a.to_void_pointer && b.to_void_pointer && ta == tb &&
        a.qualification_after != b.qualification_after)
        return prefer(!a.qualification_after, !b.qualification_after);
    /* [conv.fctptr]/1: using a noexcept pointer unchanged is also a
       proper subsequence of converting it to a potentially-throwing one. */
    if (a.identity && !b.identity &&
        (function_pointer_convertible(ta, tb) ||
         member_function_pointer_convertible(ta, tb)))
        return -1;
    if (b.identity && !a.identity &&
        (function_pointer_convertible(tb, ta) ||
         member_function_pointer_convertible(tb, ta)))
        return 1;
    /* /3.2.2: "the rank of S1 is better than the rank of S2" */
    if (a.rank != b.rank)
        return prefer(a.rank < b.rank, b.rank < a.rank);
    if (a.reference && b.reference && !a.implicit_object &&
        !b.implicit_object) {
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
       T1 can be converted to T2 by a qualification conversion".  [impl.clang]
       after CWG2352 (a reference binds directly to a pointer of more
       qualified type), a reference binding's T is the type it refers to,
       its top-level cv-qualifiers dropped */
    if (!a.implicit_object && !b.implicit_object && !(ta == tb) &&
        (is_pointer(ta) || is_member_pointer(ta)) && similar(ta, tb)) {
        int c = prefer(qualification_convertible(ta, tb),
                       qualification_convertible(tb, ta));
        if (c)
            return c;
        /* [ext:microsoft_unaligned] (types apart only by __unaligned
           convert both ways: [impl.clang] the identity is better) */
        if (a.identity != b.identity)
            return prefer(a.identity, b.identity);
    }
    /* /3.2.6: "S1 and S2 include reference bindings, and the types to
       which the references refer are the same type except for top-level
       cv-qualifiers, and the type to which the reference initialized by
       S2 refers is more cv-qualified than the type to which the reference
       initialized by S1 refers" */
    if (a.reference && b.reference) {
        /* ([basic.type.qualifier]/6: an array's cv-qualifiers are its
           elements') */
        QualifiedType x = a.target, y = b.target;
        for (;;) {
            const struct Type &xt = type_table[x.unqualified()];
            const struct Type &yt = type_table[y.unqualified()];
            if (xt.kind != Type::Kind::Array || yt.kind != Type::Kind::Array ||
                xt.bound_known != yt.bound_known || xt.bound != yt.bound)
                break;
            x = xt.operand;
            y = yt.operand;
        }
        if (x.unqualified() == y.unqualified() && x.cv() != y.cv()) {
            int c = prefer(!x.cv().without(y.cv()), !y.cv().without(x.cv()));
            if (c)
                return c;
        }
    }
    /* /4.1: "A conversion that does not convert a pointer or a pointer to
       member to bool is better than one that does." */
    if (a.pointer_to_bool != b.pointer_to_bool)
        return prefer(!a.pointer_to_bool, !b.pointer_to_bool);
    /* [ext:gnu_vector_size] [impl.clang] of two vector conversions, a
       compatible one is better than a lax one */
    if (a.vector != Sequence::VectorConversion::None &&
        b.vector != Sequence::VectorConversion::None && a.vector != b.vector)
        return prefer(a.vector == Sequence::VectorConversion::Compatible,
                      b.vector == Sequence::VectorConversion::Compatible);
    /* /4.2: "A conversion that promotes an enumeration whose underlying
       type is fixed to its underlying type is better than one that
       promotes to the promoted underlying type, if the two are
       different." */
    if (a.rank == 1 && b.rank == 1 && a.to_underlying != b.to_underlying)
        return prefer(a.to_underlying, b.to_underlying);
    /* /4.3: "If class B is derived directly or indirectly from class A,
       conversion of B* to A* is better than conversion of B* to void*";
       /4.4: "If class B is derived directly or indirectly from class A and
       class C is derived directly or indirectly from B, (4.4.1) conversion
       of C* to B* is better than conversion of C* to A*, (4.4.2) binding of
       an expression of type C to a reference to type B& is better than
       binding an expression of type C to a reference to type A&, ...
       (4.4.5) conversion of C to B is better than conversion of C to A" */
    if (a.base_from && a.base_from == b.base_from) {
        if (a.base_to && b.to_void_pointer)
            return -1;
        if (b.base_to && a.to_void_pointer)
            return 1;
        if (a.base_to && b.base_to && a.base_to != b.base_to) {
            bool ambiguous = false;
            bool a_derived = static_cast<bool>(base_step(
                class_or_none(a.base_to), class_of(b.base_to), ambiguous));
            bool b_derived = static_cast<bool>(base_step(
                class_or_none(b.base_to), class_of(a.base_to), ambiguous));
            return prefer(a_derived, b_derived);
        }
    }
    /* /4.4.3: "conversion of A::* to B::* is better than conversion of
       A::* to C::*" (a pointer to member keeps its derived class in
       base_from), /4.4.4: "conversion of B* to A* is better than
       conversion of C* to A*": the less derived source */
    if (a.base_to && a.base_to == b.base_to && a.base_from && b.base_from &&
        a.base_from != b.base_from) {
        bool ambiguous = false;
        bool a_derived = static_cast<bool>(base_step(
            class_or_none(a.base_from), class_of(b.base_from), ambiguous));
        bool b_derived = static_cast<bool>(base_step(
            class_or_none(b.base_from), class_of(a.base_from), ambiguous));
        return prefer(b_derived, a_derived);
    }
    return 0;
}

} // namespace cplusplus

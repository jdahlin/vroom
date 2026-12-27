/*
 * composite-types.h: [conv.qual]'s similar and cv-combined types,
 * [dcl.init.ref]/4's reference-related and reference-compatible types, and
 * [expr.type]/3's composite pointer type, which every operator that brings
 * two pointers together uses (doc/PLAN-sema2-migration.md).
 */
#pragma once

#include "../../context/context.h"

namespace cplusplus::sema2
{

/* [conv.qual]/2: "Two types T1 and T2 are similar if they have
   cv-decompositions with the same n such that corresponding P_i components
   are either the same or one is "array of N_i" and the other is "array of
   unknown bound of", and the types denoted by U are the same" */
bool similar_types(Type a, Type b);
/* `dropped`: or only `a`'s has one */
bool same_bounds(Type a, Type b, bool dropped = false);

/* [dcl.init.ref]/4: "cv1 T1" is reference-compatible with "cv2 T2" of
   similar (or function) types "if a prvalue of type "pointer to cv2 T2"
   can be converted to the type "pointer to cv1 T1" via a standard
   conversion sequence" (a base class of a derived one is the caller's) */
bool reference_compatible(Context &context, Type t1, Type t2);

/* [conv.qual]/3: the cv-combined type of the pointers, or pointers to
   members of one class, `a` and `b`; none when they are not similar.
   [impl.clang]: where the bounds of an array level differ, `const` is
   added at that level too */
Optional<Type> cv_combined(Context &context, Type a, Type b);

/* [expr.type]/3: the composite pointer type of the operands `a` and `b`,
   prvalues (after the array-to-pointer and function-to-pointer
   conversions) at least one of which is a pointer, a pointer to member or
   of std::nullptr_t; none when there is none */
Analysed<Optional<Type>> composite_pointer_type(Context &context, Expression a,
                                                Expression b);

/* an operand that [expr.type]/3 takes for a null pointer constant: of
   std::nullptr_t, or an integer literal of value zero */
bool is_null_pointer_operand(Expression e);

} // namespace cplusplus::sema2

#ifndef VCC_CPLUSPLUS_CALL_RULES_H
#define VCC_CPLUSPLUS_CALL_RULES_H

/*
 * [abi:calls] How a class is passed, returned and built, from the analysis
 * alone (doc/PLAN-cxx-emit.md U2c): the rules the lowering and the direct
 * builder both ask.
 */

#include "frontend/cplusplus/sema.h"

namespace cplusplus
{

/* a class non-trivial for the purposes of calls is passed and returned by
   address, which C's calling convention does not do */
bool passed_indirectly(const SemanticAnalysis &analysis, QualifiedType t);

/* a class whose objects are constructed where they are, not copied as bytes:
   one passed by address, or (move-only, or [impl.clang] trivial_abi) one whose
   copy or destruction is not trivial */
bool nontrivial_object(const SemanticAnalysis &analysis, QualifiedType t);

/* whether a function returning t writes it through the address its caller
   passes: one passed by address, or one holding a pointer that is too large
   for registers */
bool result_in_memory(const SemanticAnalysis &analysis, QualifiedType t);

/* [class.copy.elision]/1, [expr.prim]: a prvalue is built where it is used,
   which a class sees that points into itself */
bool built_in_place(const SemanticAnalysis &analysis, QualifiedType t);

/* a member of the class (or of a member class), or an array of them, is a
   pointer or a reference */
bool holds_address(const SemanticAnalysis &analysis, EntityIndex class_entity);

/* [impl.clang] a parameter or result whose convention is not implemented
   (passes_by_dropped_trivial_abi): code refuses it */
bool drops_trivial_abi(const SemanticAnalysis &analysis, QualifiedType t);

/* [class.this] the object a non-static member function is called on: its
   class, with the function's cv-qualifiers */
QualifiedType member_object_type(const SemanticAnalysis &analysis,
                                 EntityIndex function);

/* a parameter passed by address */
bool indirect_parameter(const SemanticAnalysis &analysis, EntityIndex e);

} // namespace cplusplus

#endif

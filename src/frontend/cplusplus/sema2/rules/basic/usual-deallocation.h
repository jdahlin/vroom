/*
 * usual-deallocation.h: [basic.stc.dynamic.deallocation] which deallocation
 * functions are usual ones, and which of them a delete-expression, a
 * new-expression's cleanup or a virtual destructor calls.  The rules record
 * the answer in the model (DeleteForm, NewForm, Class::deallocation), where
 * the lowering reads it.
 */
#pragma once

#include "../../context/context.h"

namespace cplusplus::sema2
{

/* the types [basic.stc.dynamic] names: std::size_t, and what <new> declares
   of std::align_val_t, std::destroying_delete_t and std::nothrow_t (the
   type `const std::nothrow_t &`) */
struct AllocationTypes {
    Type size;
    Optional<Type> align;
    Optional<Type> destroying;
    Optional<Type> nothrow;
};
AllocationTypes allocation_types(Context &context);

/* none: `f` is no usual deallocation function */
Optional<UsualParameters> usual_parameters(Function f,
                                           const AllocationTypes &types);

/* [expr.delete]/10: what a deallocation prefers of the candidates */
struct DeallocationWanted {
    bool sized = false;
    bool aligned = false;
    /* a delete-expression's: a new-expression's cleanup has no object for
       a destroying one ([expr.new]/28) */
    bool destroying = false;
};
Optional<Function> usual_deallocation(const LookupResult &found,
                                      const AllocationTypes &types,
                                      DeallocationWanted wanted);

/* [class.dtor]/13: the virtual destructor class `c` declares or, its own
   implicit, overrides: the one whose place in the virtual table calls it
   (none: it is not virtual) */
Optional<Function> virtual_destructor(Class c);

/* whether an object of class `c` is destroyed through its virtual table: not
   where `c` or its destructor is final, [impl.clang] at every level */
bool dispatches_destructor(Class c);

/* [class.free]/4: the declarations of `name` in `c`, or else in its base
   classes */
LookupResult class_deallocation_functions(Context &context, Class c, Name name);

} // namespace cplusplus::sema2

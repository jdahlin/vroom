/*
 * exception-specification.h: [except.spec] which functions and expressions
 * can exit by an exception: asked by the noexcept operator, by the type
 * relations, by a new-expression (whether its storage may have to be given
 * back) and by the lowering, for each call an exception can leave.
 */
#pragma once

#include "../model/class.h"
#include "../model/expression.h"
#include "../model/function.h"

namespace cplusplus::sema2
{

/* what the noexcept operator asks of its operand, found in one walk:
   whether it is potentially-throwing ([except.spec]/6), and [impl.clang]
   whether it surely has an effect, an assignment (a call's are only
   possible ones) */
struct OperandEffects {
    bool throwing = false;
    /* a function called whose exception specification is not known (yet:
       [class.mem]/6, [temp.inst]/15) */
    Optional<Function> unknown;
    /* (a default member initializer not instantiated yet) */
    Optional<DataMember> uninstantiated;
    bool side_effects = false;
    /* a function called, or a statement expression run */
    bool calls = false;
    void add(OperandEffects inner)
    {
        throwing = throwing || inner.throwing;
        if (!unknown)
            unknown = inner.unknown;
        if (!uninstantiated)
            uninstantiated = inner.uninstantiated;
        side_effects = side_effects || inner.side_effects;
        calls = calls || inner.calls;
    }
};
OperandEffects operand_effects(Expression e);
/* ... of one whose value, if of class type, is a temporary object, destroyed
   at the end of the full-expression ([except.spec]/6.2) */
OperandEffects temporary_effects(Expression e);

/* [except.spec]/6 (one not known: it may) */
bool potentially_throwing(Expression e);

/* [except.spec]/1, /8, /11: `f` has a non-throwing exception
   specification: as declared, or for a destructor or a defaulted member
   with no noexcept-specifier the one its subobjects give it */
bool non_throwing(Function f);

/* [except.spec]/7, /8: the default construction and the destruction of an
   object of class `c` */
bool default_construction_throws(Class c);
bool destruction_throws(Class c);
/* [except.spec]/8: the exception specification of a destructor of `c` that
   has no noexcept-specifier is non-throwing */
bool destructor_implied_non_throwing(Class c);
/* what the destructor of `c`, trivial or not, is declared to do */
OperandEffects destructor_effects(Class c);

} // namespace cplusplus::sema2

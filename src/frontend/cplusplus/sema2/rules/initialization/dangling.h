/*
 * dangling.h: [impl.clang] clang's -Wdangling and -Wreturn-stack-address: a
 * reference or a pointer to an object that ends before it does.
 */
#pragma once

#include "../../context/context.h"

namespace cplusplus::sema2
{

class DanglingRules
{
  public:
    explicit DanglingRules(Context &context) : context(context)
    {
    }
    /* `variable`, initialized by `value` */
    void initialized(Variable variable, Expression value);
    /* `value` returned by a function of the return type `returns`;
       [stmt.return], P2748R5: a reference bound to a temporary is
       ill-formed */
    Checked returned(Type returns, Expression value);

  private:
    /* what the glvalue `e` refers to, reported when it ends too early;
       `through_call`: found through the parameter of a call that is
       lifetimebound, which extends no temporary's lifetime */
    void refers(Expression e, bool through_call);
    /* ... what the pointer, or the object that holds one, `e` points to */
    void points(Expression e, bool through_call);
    void call(Expression e);
    void name(Expression e, bool through_call);
    void temporary(Location at, bool through_call);
    void local(Location at, Variable variable);
    Context &context;
    /* the variable initialized; none: the value is returned */
    Optional<Variable> bound;
    /* a reference is made, no pointer */
    bool reference = false;
    /* the reference variable named that what is reported was found through */
    Optional<Location> place;
    Checked result = done;
};

} // namespace cplusplus::sema2

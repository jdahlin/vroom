/*
 * local-class.h: [class.local] Local class declarations.
 */
#pragma once

#include "../../context/context.h"

namespace cplusplus::sema2
{

/* [class.pre]/1: the class-key as it is written */
const char *class_key_spelling(ClassKey key);

class LocalClassRules
{
  public:
    explicit LocalClassRules(Context &context) : context(context)
    {
    }
    /* [class.local]/1: "A declaration in a local class cannot odr-use
       ([basic.def.odr]) a local entity from an enclosing scope": `variable`, just named at `at`.  One that may be a constant is odr-used
       or not by what is done with its value: the checks below (a failure is
       a refusal: an error is reported, and the name one all the same) */
    Checked named(Location at, Variable variable);
    /* [expr.const]/4: the initializer of a reference of an enclosing function
       that is usable in constant expressions, which names no variable of the
       function: what the reference's name there is */
    Optional<Expression> constant_reference(Variable variable);
    /* ... of `f`'s definition: its mem-initializers and `body` */
    Checked definition(Function f, Statement body);
    /* ... of a default member initializer or a default argument, `e`, of an
       object of `type`: reported, the expression one all the same */
    void initializer(Expression e, Type type);
    /* [class.static.data]/2: "A static data member shall not be a direct
       member of an unnamed or local class or of a (possibly indirectly)
       nested class thereof" (`at`, `name`: of one of `of`, a class defined with `key`) */
    Checked static_data_member(Location at, Name name, Class of,
                               const char *key);

    bool outside_default_argument(Variable variable) const;

  private:
    /* whether `variable` is one of a function around the innermost class
       of the current scope */
    bool encloses(Variable variable) const;
    Failed odr_used(Location at, Variable variable);
    Failed variable_used(Location at, Variable variable);
    Context &context;
};

} // namespace cplusplus::sema2

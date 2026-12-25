/*
 * lambda-escape.h: [impl.vcc] vcc's own style rule 15: a lambda that
 * captures by reference does not outlive its scope.  -Wlambda-escape (off by
 * default).
 *
 * A closure type has no name and no assignment, and a captureless lambda
 * alone converts to a function pointer, so a closure leaves its scope only as
 * a template argument: the places a template can keep it are
 *
 *   field   a non-static data member of such a type (or a reference or a
 *           pointer to one) of a class that is no closure
 *   static  a variable of static or thread storage duration of such a type
 *   return  a function returning such a type
 *   new     a new-expression of such a type
 *   cast    a conversion to a pointer to void or to a character type of a
 *           pointer to one
 *
 * "such a type": a closure that captures by reference, one that holds such a
 * closure by value, and a class derived from either (Overloaded).
 */
#pragma once

#include "../../context/context.h"

namespace cplusplus::sema2
{

class LambdaEscapes
{
  public:
    explicit LambdaEscapes(Context &context) : context(context)
    {
    }
    /* the members, statics and functions' returns, of the whole unit
       (instantiations included), when the options ask for the warning */
    void unit();
    /* a new-expression at `at` of an object of type `allocated` */
    void allocated(Location at, Type allocated);
    /* a conversion at `at` of a value of type `from` to the type `to` */
    void converted(Location at, Type from, Type to);

  private:
    void escapes(Location at, const char *how);
    Context &context;
};

} // namespace cplusplus::sema2

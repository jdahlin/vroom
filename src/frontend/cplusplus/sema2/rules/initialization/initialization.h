/*
 * initialization.h: the rules of [dcl.init] (doc/PLAN-sema2.md).
 */
#pragma once

#include "../../context/context.h"
#include "../../syntax/syntax.h"

namespace cplusplus::sema2
{

class InitializationRules
{
  public:
    explicit InitializationRules(Context &context) : context(context)
    {
    }
    /* [dcl.init]/15: "The initialization that occurs in the = form of a
       brace-or-equal-initializer or condition, as well as in argument
       passing, function return, ... is called copy-initialization":
       an object of type `destination` from the expression `initializer`;
       the value it is initialized with */
    /* [expr.const]/11: a prvalue that is a constant expression */
    /* (none: a call, whose constant evaluation is not analysed yet) */
    Analysed<bool> is_constant(Expression prvalue);
    /* [expr.const]/11: its value, when it is a constant expression */
    Analysed<Optional<uint64_t>> constant_value(Expression prvalue);
    Analysed<Expression> copy_initialize(Type destination,
                                         Expression initializer);
    /* [dcl.init.ref]/5: a reference of type `reference` bound to
       `initializer`: the glvalue it refers to */
    Analysed<Expression> bind_reference(ReferenceType reference,
                                        Expression initializer);

    /* [dcl.init]/16: an object of type `destination` from the initializer
       as written (a brace-or-equal-initializer or ( expression-list )) */
    Analysed<Expression> initialize(Type destination, SyntaxElement written);
    /* [conv.array], [conv.func], [conv.lval]: `e` as a prvalue, an array
       or a function as a pointer */
    Analysed<Expression> pointer_value(Expression e);

  private:
    Analysed<Expression> prvalue(Expression e);
    Analysed<Expression> converted_value(Type destination,
                                         Expression initializer);
    Analysed<Expression> pointer_conversion(PointerType pointer,
                                            Expression initializer);
    Context &context;
};

} // namespace cplusplus::sema2

/*
 * initialization.cpp: [dcl.init] Initializers.
 */
#include "initialization.h"

namespace cplusplus::sema2
{

/* [dcl.init]/17: "The semantics of initializers are as follows.  The
   destination type is the type of the object or reference being
   initialized and the source type is the type of the initializer
   expression." */
Analysed<Expression>
InitializationRules::copy_initialize(Type destination, Expression initializer)
{
    /* 17.1-17.8: braced-init-lists, references, character arrays, (),
       arrays, class types and class source types: the model has only
       fundamental types, so none of them applies yet */

    /* 17.9: "Otherwise, the initial value of the object being initialized
       is the (possibly converted) value of the initializer expression.  A
       standard conversion sequence ([conv]) will be used, if necessary, to
       convert the initializer expression to the cv-unqualified version of
       the destination type" */
    if (!initializer.is_prvalue())
        return context.not_yet(initializer.at(), "conv.lval",
                               "the lvalue-to-rvalue conversion");
    if (initializer.type() == destination)
        return initializer; /* [over.ics.scs]: the identity conversion */
    return context.not_yet(initializer.at(), "conv", "a standard conversion");
}

} // namespace cplusplus::sema2

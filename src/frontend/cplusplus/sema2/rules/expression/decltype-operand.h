/*
 * decltype-operand.h: [dcl.type.decltype]/2, [basic.def.odr]/12.9: the
 * analysis of one decltype-specifier's operand, written or substituted.
 * "If the operand of a decltype-specifier is a prvalue ... no temporary is
 * introduced for the prvalue.  The type of the prvalue may be incomplete or
 * an abstract class type", and its destructor is not used: that is said of
 * the operand's own call, or the right operand of its comma, which is known
 * once all of the operand is.  The checks of the results of the calls in it
 * wait until then.
 */
#pragma once

#include "../../context/context.h"
#include "../../context/restore.h"

namespace cplusplus::sema2
{

/* [basic.def.odr]/12.9, [class.dtor]/15: a call's result of class type is
   of a complete one, its destructor accessible: checked at once, or by the
   DecltypeOperand whose operand the call is directly in */
Checked call_result(Context &context, const CallResult &result);
/* `call` is the call whose result was last checked by call_result() for its
   function and place: known by it from here on */
Expression call_made(Context &context, Expression call);

class DecltypeOperand
{
  public:
    /* the operand, an unevaluated one, is analysed from here on, until this
       is destroyed (a failed one's checks are dropped) */
    explicit DecltypeOperand(Context &context);
    ~DecltypeOperand();
    DecltypeOperand(const DecltypeOperand &) = delete;
    DecltypeOperand &operator=(const DecltypeOperand &) = delete;
    /* the operand is `e`: the checks of every call's result but its own
       (within the Trap of a substitution, whose failures they are) */
    Checked finish(Expression e);

  private:
    Context &context;
    Restore<uint32_t> unevaluated;
    Restore<uint32_t> of_operand;
    /* its calls' results are those of Context::decltype_calls from here */
    uint32_t first;
};

} // namespace cplusplus::sema2

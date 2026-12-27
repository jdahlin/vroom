/*
 * placeholder-deduction.h: [dcl.type.auto.deduct] the type a placeholder is
 * deduced as: a variable's from its initializer, a function's from its
 * return statements.
 */
#pragma once

#include "../../context/context.h"

namespace cplusplus::sema2
{

class PlaceholderRules
{
  public:
    explicit PlaceholderRules(Context &context) : context(context)
    {
    }
    /* [dcl.type.auto.deduct]/4: U, the type that replaces the
       placeholder, and T', the variable's type: T with U for it */
    struct Deduction {
        Type replacement, completed;
    };
    Analysed<Deduction> deduced_type(Location at, Optional<Name> variable,
                                     Type declared, Expression initial);
    /* [dcl.spec.auto]/3: a function's return type, deduced */
    Analysed<Type> deduce_return(Function f, Location at,
                                 Optional<Expression> operand);
    Checked finish_return_deduction(Function f);
    Checked return_deduced(Location at, Function f);
    /* [dcl.type.auto.deduct]/2.2: E, a deduced variable's initializer */
    Analysed<Expression> placeholder_initializer(SyntaxElement id,
                                                 SyntaxElement placeholder,
                                                 SyntaxElement initializer);
    Analysed<Deduction> deduced_type(SyntaxElement id, Type declared,
                                     Expression initial)
    {
        return deduced_type(context.location(id), context.name(id), declared,
                            initial);
    }

  private:
    /* [dcl.type.decltype]/1 */
    Type decltype_of(Expression e);
    Analysed<Type> deduced_list_type(Location at, Expression list);
    [[gnu::cold]] Failed not_deduced(Location at, Optional<Name> variable,
                                     Type declared, Expression initial);
    /* [dcl.type.auto.deduct]/6 */
    Checked placeholder_constraint_holds(Location at, Type declared,
                                         Type deduced);
    Analysed<Deduction> unconstrained_type(Location at, Optional<Name> variable,
                                           Type declared, Expression initial);
    Context &context;
};

} // namespace cplusplus::sema2

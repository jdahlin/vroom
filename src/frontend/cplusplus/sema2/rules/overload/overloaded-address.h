/*
 * overloaded-address.h: [over.over] Address of an overloaded function: the
 * function of an overload set (ExpressionKind::OverloadSet) that a target
 * type chooses.  The rule that knows the target (an initialization, a
 * conversion, a cast) asks for it before anything else reads the operand,
 * whose type says nothing.
 */
#pragma once

#include "../../context/context.h"
#include "../../model/expression.h"

namespace cplusplus::sema2
{

class OverloadedAddress
{
  public:
    explicit OverloadedAddress(Context &context) : context(context)
    {
    }
    /* one that deduction or ranking asks: what makes the function chosen
       ill-formed to name is the conversion's to report, once */
    static OverloadedAddress question(Context &context)
    {
        OverloadedAddress asked(context);
        asked.is_question = true;
        return asked;
    }
    /* `e` waits for `target` to choose (a dependent one's at
       instantiation) */
    static bool to_resolve(Expression e, Type target)
    {
        return e.kind() == ExpressionKind::OverloadSet &&
               !e.is_type_dependent() && !target.is_dependent() &&
               !target.without_reference().as_class();
    }
    /* /1-/5: the function of `set` that `target` chooses, named or its
       address as written; none when none or several match (nothing is
       reported) */
    Analysed<Optional<Expression>> chosen(Expression set, Type target);
    /* ... reported when none is */
    Analysed<Expression> resolved(Expression set, Type target);
    /* [over.over] with no target: a template-id that "identifies a single
       function template specialization" is that one; any other set stays */
    Analysed<Expression> alone(Expression set);
    /* [impl.clang]: a cast to a type of no function chooses the one of the
       set whose address can be taken (else: the set) */
    Analysed<Expression> only_addressable(Expression set);
    /* the function type a target of that type asks for */
    static Optional<FunctionType> function_of(Type target);
    /* `e`, of a set the one it identifies, where no target can come */
    Analysed<Expression> settled(Expression e)
    {
        if (e.kind() != ExpressionKind::OverloadSet || e.is_type_dependent())
            return e;
        return without_target(e);
    }
    /* ... where none can come: any other set is an error */
    Analysed<Expression> without_target(Expression set);
    /* the specialization a template-id identifies, a pack its explicit
       arguments alone ([temp.arg.explicit]/4); any other set stays */
    Analysed<Expression> single_specialization(Expression set);
    /* /1: & before the set */
    Analysed<Expression> with_address(Location at, Expression set);
    /* (prefix-fact.h) none of the set was chosen, which any of them may be
       the reason for */
    void none_chosen(Expression set);
    /* [conv.fctptr]/1, [dcl.init.ref]/4: a function of type `from` is one
       of type `to`: the same, or but for `from`'s noexcept */
    bool compatible(Type from, Type to);
    /* a set where no target chooses of it */
    [[gnu::cold, gnu::noinline]] Failed unresolved(Expression set);

  private:
    Analysed<Expression> most_constrained(Expression set);
    /* the set's explicit arguments */
    void explicit_arguments(Expression set, OwnedArray<TemplateArgument> *out);
    /* the function chosen, named at the set's place */
    Analysed<Expression> named(Expression set, Function f);
    Context &context;
    bool is_question = false;
};

} // namespace cplusplus::sema2

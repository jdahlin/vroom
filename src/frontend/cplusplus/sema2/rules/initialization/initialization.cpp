/*
 * initialization.cpp: [dcl.init] Initializers.
 */
#include "initialization.h"
#include "../expression/expressions.h"

namespace cplusplus::sema2
{

/* [dcl.init]/16: "The form of initialization (using parentheses or =) is
   generally insignificant, but does matter when the initializer or the
   entity being initialized has a class type" */
Analysed<Expression> InitializationRules::initialize(Type destination,
                                                     SyntaxElement written)
{
    SyntaxElement clause = syntax::equal_initializer_clause(written);
    if (!clause)
        return context.not_yet(written, "dcl.init",
                               "an initializer other than = expression");
    /* [dcl.init]/15: the = form is copy-initialization */
    ExpressionRules expressions(context);
    auto value = expressions.expression(clause);
    if (!value)
        return value.failure();
    return copy_initialize(destination, *value);
}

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
    /* (the initializer's own cv-qualifiers go with [conv.lval]/1 below:
       the prvalue's type is "the cv-unqualified version of T") */
    if (!(initializer.type().unqualified() == destination.unqualified()))
        return context.not_yet(initializer.where(), "conv",
                               "a standard conversion");
    if (initializer.is_prvalue())
        return initializer; /* [over.ics.scs]: the identity conversion */
    /* [conv.lval]/1: "A glvalue of a non-function, non-array type T can be
       converted to a prvalue"; a class type's is a copy ([class.copy.ctor]) */
    if (initializer.type().as_class())
        return context.not_yet(initializer.where(), "class.copy.ctor",
                               "copying an object of class type");
    return context.lvalue_to_rvalue(initializer);
}

/* [expr.const]/11: "A constant expression is either a glvalue core
   constant expression that refers to an entity that is a permitted result
   of a constant expression ..., or a prvalue core constant expression";
   /5.8: an lvalue-to-rvalue conversion is one only of an object "usable in
   constant expressions" (/4: a constexpr variable).  Of the model's
   prvalues: a literal, and the value of a constexpr variable */
Analysed<bool> InitializationRules::is_constant(Expression prvalue)
{
    switch (prvalue.kind()) {
    case ExpressionKind::Literal:
        return true;
    case ExpressionKind::LvalueToRvalue: {
        auto variable = prvalue.operand().named().as_variable();
        return variable && variable->is_constexpr();
    }
    /* /5.2: "an invocation of a non-constexpr function" is not a core
       constant expression; of a constexpr function, its evaluation
       decides */
    case ExpressionKind::Call:
        if (prvalue.called().constexpr_kind() == ConstexprKind::None)
            return false;
        return context.not_yet(prvalue.where(), "expr.const",
                               "the constant evaluation of a call");
    case ExpressionKind::Name:
        return false;
    }
    return false;
}

} // namespace cplusplus::sema2

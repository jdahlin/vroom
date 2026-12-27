/*
 * logical-operators.cpp: the operators that sequence their operands:
 * [expr.log.and], [expr.log.or] and [expr.comma].
 */
#include <array>
#include "../../context/expression-nodes.h"
#include "../conversion/standard-conversions.h"
#include "../initialization/initialization.h"
#include "expressions.h"
#include "../overload/overloaded-address.h"
#include "lambda.h"

namespace cplusplus::sema2
{

/* [conv]/5: "Certain language constructs require that an expression be
   converted to a Boolean value.  An expression E appearing in such a
   context is said to be contextually converted to bool and is well-formed
   if and only if the declaration bool t(E); is well-formed"; none when
   nothing converts it */
Analysed<Optional<Expression>>
ExpressionRules::contextually_converted(Location at, Expression e)
{
    /* [temp.dep.expr]: converted at instantiation */
    if (e.is_type_dependent())
        return Optional<Expression>(e);
    Type boolean = Type::fundamental(FundamentalType::Bool);
    /* [temp.res]/8: a member class of the current instantiation defined
       later, whose conversion functions each instantiation has: a
       conversion to bool made there */
    if (auto c = e.type().as_class();
        c && !e.type().is_complete() && e.type().is_instantiation_dependent()) {
        std::array<Expression, 1> operand{e};
        return Optional<Expression>(made_dependent(
            at, DependentForm::Cast, static_cast<uint8_t>(WrittenCast::Static),
            CheckedSpan<const Expression>(operand.data(), operand.size()),
            boolean));
    }
    if (e.type().as_class()) {
        InitializationRules initialization(
            context, {.kind = InitializedEntity::Kind::Variable,
                      .written = {},
                      .place = at});
        initialization.direct = true;
        return initialization.converted_if_viable(boolean, e);
    }
    auto value = InitializationRules(context).pointer_value(e);
    if (!value)
        return value.failure();
    /* [dcl.init]/17.8: "Otherwise, if the initialization is
       direct-initialization, the source type is std::nullptr_t, and the
       destination type is bool, the initial value of the object being
       initialized is false" */
    if (value->type().fundamental_type() == FundamentalType::StdNullptrT) {
        auto converted = ConversionRules(context).apply(
            *value, boolean, {.operation = ConversionKind::Boolean});
        if (!converted)
            return converted.failure();
        return Optional<Expression>(*converted);
    }
    return ConversionRules(context).arithmetic(*value, boolean);
}

/* clang's message of an operand that is not contextually converted */
Failed ExpressionRules::not_contextually_bool(Location at, Expression e)
{
    return context.ill_formed(at, "conv",
                              "value of type '{}' is not contextually "
                              "convertible to 'bool'",
                              e.type());
}

/* [expr.log.and]/1: "The operands are both contextually converted to bool
   ([conv]).  The result is true if both operands are true and false
   otherwise."  [expr.log.or]/1: "The operands are both contextually
   converted to bool ([conv]).  It returns true if either of its operands
   is true, and false otherwise."  /2: "The result is a bool." */
template <class Operation>
Analysed<Expression> ExpressionRules::logical_operation(Operation written,
                                                        bool and_)
{
    /* a && b && c && ... groups to the left, as deep as it is long: a loop,
       from the innermost operation out, not a recursion */
    ScratchFrame<Operation> chain(context.scratch);
    chain.append(written);
    while (true) {
        SyntaxElement left = chain[chain.size() - 1].binary().left();
        if (left.is_token() || !Operation::accepts(left.kind()))
            break;
        chain.append(Operation(left));
    }
    auto value = expression(operands_of(chain[chain.size() - 1]).left);
    for (uint32_t i = chain.size(); i-- > 0;)
        value = logical_operation(value, chain[i], operands_of(chain[i]), and_);
    return value;
}

template Analysed<Expression>
ExpressionRules::logical_operation(LogicalAndOperation written, bool and_);
template Analysed<Expression>
ExpressionRules::logical_operation(LogicalOrOperation written, bool and_);

Analysed<Expression>
ExpressionRules::logical_operation(Analysed<Expression> left,
                                   SyntaxElement written, BinaryOperands parts,
                                   bool and_)
{
    auto right = expression(parts.right);
    if (auto poison = poisoned(left, right))
        return *poison;
    if (auto dependent =
            dependent_operation(written, DependentForm::Logical,
                                static_cast<uint8_t>(and_), *left, *right))
        return *dependent;
    return logical_values(context.location(parts.op), and_, *left, *right);
}

/* the same of operands analysed already, the operator at `at` */
Analysed<Expression> ExpressionRules::logical_values(Location at, bool and_,
                                                     Expression left,
                                                     Expression right)
{
    /* [over.match.oper]/2: an operand of class or enumeration type may
       call an operator function */
    if (overloadable(left) || overloadable(right)) {
        PreprocessingOpOrPunc op = PreprocessingOpOrPunc::BarBar;
        if (and_)
            op = PreprocessingOpOrPunc::AmpersandAmpersand;
        auto called = overloaded_operator(at, op, left, right);
        if (!called)
            return called.failure();
        if (*called)
            return **called;
    }
    if (left.type().as_vector() || right.type().as_vector()) {
        InitializationRules initialization(context);
        auto a = initialization.pointer_value(left);
        if (!a)
            return a.failure();
        auto b = initialization.pointer_value(right);
        if (!b)
            return b.failure();
        return vector_logical(at, and_, *a, *b);
    }
    auto l = contextually_converted(at, left);
    if (!l)
        return l.failure();
    auto r = contextually_converted(at, right);
    if (!r)
        return r.failure();
    /* clang: each operand that is not, then the operands */
    if (!*l || !*r) {
        if (!*l)
            not_contextually_bool(left.where(), left);
        if (!*r)
            not_contextually_bool(right.where(), right);
        return invalid_operands(at, left, right);
    }
    return new (context) LogicalExpression(at, and_, **l, **r);
}

/* [expr.comma]/1: "A pair of expressions separated by a comma is
   evaluated left-to-right; the left expression is a discarded-value
   expression.  The left expression is sequenced before the right
   expression.  The type and value of the result are the type and value
   of the right operand; the result is of the same value category as its
   right operand" */
Analysed<Expression> ExpressionRules::comma_operation(SyntaxElement written,
                                                      BinaryOperands parts)
{
    auto left = expression(parts.left);
    auto right = expression(parts.right);
    if (auto poison = poisoned(left, right))
        return *poison;
    for (Expression operand : {*left, *right})
        if (Checked used = not_member_function(operand); !used)
            return used.failure();
    if (auto dependent = dependent_operation(written, DependentForm::Comma, 0,
                                             *left, *right))
        return *dependent;
    /* [impl.clang] -Wunused-value: a left operand that is a literal or
       names a variable or an enumerator (of the forms clang warns of, the
       ones that are surely without effect; clang says nothing of a void
       one, as libc++'s `decltype(f())()`) */
    Expression plain = *left;
    if (plain.kind() == ExpressionKind::LvalueToRvalue)
        plain = plain.operand();
    bool classes = left->type().as_class() || right->type().as_class();
    if (!classes && !plain.type().is_void() &&
        (plain.kind() == ExpressionKind::Literal ||
         plain.kind() == ExpressionKind::Enumerator ||
         (plain.kind() == ExpressionKind::Name && !plain.type().is_volatile())))
        context.warning(context.location(parts.left), "unused-value",
                        "left operand of comma operator has no effect");
    return comma_values(context.location(written), *left, *right);
}

/* the same of operands analysed already (an instantiation's) */
Analysed<Expression> ExpressionRules::comma_values(Location at, Expression left,
                                                   Expression right)
{
    /* [over.match.oper]/2 */
    if (overloadable(left) || overloadable(right)) {
        auto called =
            overloaded_operator(at, PreprocessingOpOrPunc::Comma, left, right);
        if (!called)
            return called.failure();
        if (*called)
            return **called;
    }
    /* (a comma's operands are no targets of [over.over]/1) */
    for (Expression *operand : {&left, &right}) {
        if (operand->kind() != ExpressionKind::OverloadSet)
            continue;
        auto named = OverloadedAddress(context).without_target(*operand);
        if (!named)
            return named.failure();
        *operand = *named;
    }
    /* /1: "the left expression is a discarded-value expression" */
    auto value = discarded(left);
    if (!value)
        return value.failure();
    return new (context) CommaResult(at, *value, right);
}

} // namespace cplusplus::sema2

/*
 * logical-operators.cpp: the operators that sequence their operands:
 * [expr.log.and], [expr.log.or], [expr.cond] and [expr.comma].
 */
#include "../../context/expression-nodes.h"
#include "../conversion/standard-conversions.h"
#include "../initialization/initialization.h"
#include "expressions.h"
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
Analysed<Expression> ExpressionRules::logical_operation(SyntaxElement written,
                                                        BinaryOperands parts,
                                                        bool and_)
{
    auto left = expression(parts.left);
    if (!left)
        return left.failure();
    auto right = expression(parts.right);
    if (!right)
        return right.failure();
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
    if (!left)
        return left.failure();
    auto right = expression(parts.right);
    if (!right)
        return right.failure();
    for (Expression operand : {*left, *right})
        if (Checked used = not_member_function(operand); !used)
            return used.failure();
    if (auto dependent = dependent_operation(written, DependentForm::Comma, 0,
                                             *left, *right))
        return *dependent;
    /* [impl.clang] -Wunused-value: a left operand that is a literal or
       names a variable or an enumerator (of the forms clang warns of, the
       ones that are surely without effect) */
    Expression plain = *left;
    if (plain.kind() == ExpressionKind::LvalueToRvalue)
        plain = plain.operand();
    bool classes = left->type().as_class() || right->type().as_class();
    if (!classes &&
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
    /* [expr.context]/2: a discarded volatile glvalue is read */
    Expression discarded = left;
    if (!left.is_prvalue() && left.type().is_volatile() &&
        !left.type().as_class()) {
        auto value = InitializationRules(context).pointer_value(left);
        if (!value)
            return value.failure();
        discarded = *value;
    }
    return new (context) CommaResult(at, discarded, right);
}

/* [expr.cond]: the condition, then one of the operands, of one type and
   value category (the cases of operands that are glvalues of the same
   type, arithmetic or enumeration prvalues, or void) */
Analysed<Expression>
ExpressionRules::conditional_operation(ConditionalOperation written)
{
    auto parts = written.conditional();
    auto condition = expression(parts.condition());
    if (!condition)
        return condition.failure();
    auto if_true = expression(parts.then());
    if (!if_true)
        return if_true.failure();
    auto if_false = expression(parts.otherwise());
    if (!if_false)
        return if_false.failure();
    /* /1: "The first expression is contextually converted to bool" */
    if (auto dependent =
            dependent_operation(written, DependentForm::Conditional, 0,
                                *condition, *if_true, *if_false))
        return *dependent;
    return conditional_values(
        context.location(written),
        context.location(syntax::conditional_question(written)), *condition,
        *if_true, *if_false);
}

/* the same of operands analysed already, the ? at `question` */
Analysed<Expression> ExpressionRules::conditional_values(Location at,
                                                         Location question,
                                                         Expression condition,
                                                         Expression if_true,
                                                         Expression if_false)
{
    /* (a vector of integers chooses lane by lane) */
    if (auto vector = condition.type().as_vector();
        vector && vector->element().is_integral())
        return vector_conditional(at, condition, if_true, if_false);
    auto converted = contextually_converted(condition.where(), condition);
    if (!converted)
        return converted.failure();
    if (!*converted)
        return not_contextually_bool(condition.where(), condition);
    Type t = if_true.type();
    Type f = if_false.type();
    /* /2: "If either the second or the third operand has type void, one of
       the following shall hold: ... (2.2) Both the second and the third
       operands have type void; the result is of type void and is a
       prvalue"; (2.1) one is a throw-expression: the result is the
       other's */
    bool throws_first = if_true.kind() == ExpressionKind::Throw;
    if (throws_first != (if_false.kind() == ExpressionKind::Throw)) {
        Expression other = if_true;
        if (throws_first)
            other = if_false;
        if (other.type().as_class())
            return context.not_yet(at, "expr.cond",
                                   "a conditional of a class operand");
        return new (context)
            ConditionalChoice(at, **converted, if_true, if_false, other);
    }
    if (t.is_void() || f.is_void()) {
        if (!t.is_void())
            return context.ill_formed(question, "expr.cond",
                                      "right operand to ? is void, but left "
                                      "operand is of type '{}'",
                                      t);
        if (!f.is_void())
            return context.ill_formed(question, "expr.cond",
                                      "left operand to ? is void, but right "
                                      "operand is of type '{}'",
                                      f);
        return new (context)
            ConditionalChoice(at, **converted, if_true, if_false);
    }
    /* /5: "If the second and third operands are glvalues of the same value
       category and have the same type, the result is of that type and
       value category" */
    if (if_true.category() == if_false.category() && !if_true.is_prvalue() &&
        t == f) {
        if (t.as_class())
            return context.not_yet(at, "expr.cond",
                                   "a conditional of class glvalues");
        return new (context)
            ConditionalChoice(at, **converted, if_true, if_false);
    }
    if (t.as_class() || f.as_class())
        return context.not_yet(at, "expr.cond",
                               "a conditional of a class operand");
    /* /7: "Lvalue-to-rvalue, array-to-pointer, and function-to-pointer
       standard conversions are performed on the second and third
       operands." */
    InitializationRules initialization(context);
    auto a = initialization.pointer_value(if_true);
    if (!a)
        return a.failure();
    auto b = initialization.pointer_value(if_false);
    if (!b)
        return b.failure();
    Type x = a->type().unqualified();
    Type y = b->type().unqualified();
    /* /7.1: "The second and third operands have the same type; the result
       is of that type and the result object is initialized using the
       selected operand" */
    if (x == y && !x.as_pointer())
        return new (context) ConditionalChoice(at, **converted, *a, *b);
    /* [impl.clang]: vectors as a binary operator's operands, two extended
       ones of one size too */
    if (x.as_vector() || y.as_vector()) {
        Expression l = *a;
        Expression r = *b;
        auto common = vector_operands(at, l, r);
        if (!common)
            return common.failure();
        if (!*common)
            return context.not_yet(at, "ext:gnu_vector_size",
                                   "a conditional of vectors of these types");
        return new (context) ConditionalChoice(at, **converted, l, r);
    }
    /* /7.4: "One or both of the second and third operands have
       pointer-to-member type; pointer to member conversions ([conv.mem]),
       function pointer conversions ([conv.fctptr]), and qualification
       conversions ([conv.qual]) are performed to bring them to their
       composite pointer type ([expr.type])." */
    if (x.as_member_pointer() || y.as_member_pointer()) {
        Expression l = *a;
        Expression r = *b;
        auto composite = composite_member_pointer(at, l, r);
        if (!composite)
            return composite.failure();
        if (*composite)
            return new (context) ConditionalChoice(at, **converted, l, r);
    }
    /* /7.2: "The second and third operands have arithmetic or enumeration
       type; the usual arithmetic conversions are performed to bring them
       to a common type, and the result is of that type." */
    bool arithmetic = (x.is_arithmetic() || x.is_enumeration()) &&
                      (y.is_arithmetic() || y.is_enumeration());
    /* [expr.arith.conv]/1.1: "If either operand is of scoped enumeration
       type, no conversions are performed; if the other operand does not
       have the same type, the expression is ill-formed." (not the same
       type: /7.1 took that) */
    if (arithmetic && (x.is_scoped_enumeration() || y.is_scoped_enumeration()))
        arithmetic = false;
    if (!arithmetic) {
        if (x.as_pointer() || y.as_pointer())
            return context.not_yet(at, "expr.cond",
                                   "a conditional of pointer operands");
        return context.ill_formed(question, "expr.cond",
                                  "incompatible operand types ('{}' and '{}')",
                                  if_true.type(), if_false.type());
    }
    ConversionRules conversions(context);
    Expression l = conversions.promote_enumeration(*a);
    Expression r = conversions.promote_enumeration(*b);
    auto common = conversions.usual_arithmetic(l, r);
    if (!common)
        return common.failure();
    if (auto unmodelled = unmodelled_floating(common->fundamental_type()))
        return context.not_yet(at, "expr.arith.conv", unmodelled->operation);
    return new (context) ConditionalChoice(at, **converted, l, r);
}

} // namespace cplusplus::sema2

/*
 * binary-operators.cpp: [expr.mul], [expr.add], [expr.shift], [expr.rel],
 * [expr.eq], [expr.bit.and], [expr.xor], [expr.or]: the binary operators
 * of integral operands, which share their form (their constant values are
 * context/source.cpp's binary_value, their warnings initialization.cpp's
 * check_full_expression).
 */
#include "expressions.h"
#include "../../context/expression-nodes.h"
#include "../conversion/standard-conversions.h"
#include "../initialization/initialization.h"

namespace cplusplus::sema2
{

struct Spelling {
    PreprocessingOpOrPunc punctuator;
    BinaryOperator op;
};

/* the operators of the expression's form, by punctuator */
static constexpr std::array binary_spellings = {
    Spelling{.punctuator = PreprocessingOpOrPunc::Star,
             .op = BinaryOperator::Multiply},
    Spelling{.punctuator = PreprocessingOpOrPunc::Slash,
             .op = BinaryOperator::Divide},
    Spelling{.punctuator = PreprocessingOpOrPunc::Percent,
             .op = BinaryOperator::Remainder},
    Spelling{.punctuator = PreprocessingOpOrPunc::Plus,
             .op = BinaryOperator::Add},
    Spelling{.punctuator = PreprocessingOpOrPunc::Minus,
             .op = BinaryOperator::Subtract},
    Spelling{.punctuator = PreprocessingOpOrPunc::LessLess,
             .op = BinaryOperator::ShiftLeft},
    Spelling{.punctuator = PreprocessingOpOrPunc::GreaterGreater,
             .op = BinaryOperator::ShiftRight},
    Spelling{.punctuator = PreprocessingOpOrPunc::Less,
             .op = BinaryOperator::Less},
    Spelling{.punctuator = PreprocessingOpOrPunc::Greater,
             .op = BinaryOperator::Greater},
    Spelling{.punctuator = PreprocessingOpOrPunc::LessEqual,
             .op = BinaryOperator::LessEqual},
    Spelling{.punctuator = PreprocessingOpOrPunc::GreaterEqual,
             .op = BinaryOperator::GreaterEqual},
    Spelling{.punctuator = PreprocessingOpOrPunc::EqualEqual,
             .op = BinaryOperator::Equal},
    Spelling{.punctuator = PreprocessingOpOrPunc::ExclamationEqual,
             .op = BinaryOperator::NotEqual},
    Spelling{.punctuator = PreprocessingOpOrPunc::Ampersand,
             .op = BinaryOperator::BitAnd},
    Spelling{.punctuator = PreprocessingOpOrPunc::Caret,
             .op = BinaryOperator::BitXor},
    Spelling{.punctuator = PreprocessingOpOrPunc::Bar,
             .op = BinaryOperator::BitOr},
};

/* the operator a punctuator spells, of the expression's form */
static Optional<BinaryOperator> binary_operator(SyntaxElement op)
{
    for (const Spelling &s : binary_spellings)
        if (op.is(s.punctuator))
            return s.op;
    return none_value;
}

/* the punctuator of the operator, its primary spelling */
static PreprocessingOpOrPunc binary_token(BinaryOperator op)
{
    for (const Spelling &s : binary_spellings)
        if (s.op == op)
            return s.punctuator;
    VBUG("a binary operator of no punctuator");
}

/* [expr.rel]/1: "The relational operators group left-to-right"; [expr.eq]:
   the equality operators: both yield bool */
static bool compares(BinaryOperator op)
{
    switch (op) {
    case BinaryOperator::Less:
    case BinaryOperator::Greater:
    case BinaryOperator::LessEqual:
    case BinaryOperator::GreaterEqual:
    case BinaryOperator::Equal:
    case BinaryOperator::NotEqual:
        return true;
    default:
        return false;
    }
}

/* [expr.mul]/2, [expr.add]/1, [expr.shift]/1, [expr.rel]/2, [expr.eq]/2,
   [expr.bit.and]/1, [expr.xor]/1, [expr.or]/1: what an operand of
   arithmetic type may be: an integral or floating-point one here; a
   pointer (of +, -, the relational and equality operators) is not in the
   model yet */
Analysed<Expression> ExpressionRules::binary_operation(SyntaxElement written,
                                                       BinaryOperands parts)
{
    auto op = binary_operator(parts.op);
    if (!op)
        return context.not_yet(written, "expr.compound", "this operator");
    auto left = expression(parts.left);
    if (!left)
        return left.failure();
    auto right = expression(parts.right);
    if (!right)
        return right.failure();
    return binary_values(parts.op, *op, *left, *right);
}

Analysed<Expression> ExpressionRules::binary_values(SyntaxElement at,
                                                    BinaryOperator op,
                                                    Expression left,
                                                    Expression right)
{
    if (auto dependent = dependent_operation(
            at, DependentForm::Binary, static_cast<uint8_t>(op), left, right))
        return *dependent;
    /* [over.match.oper]/2 (below) */
    if (left.type().as_class() || right.type().as_class()) {
        auto called = overloaded_operator(at, binary_token(op), left, right);
        if (!called)
            return called.failure();
        if (*called)
            return **called;
        return invalid_operands(at, left, right);
    }
    return binary_values(context.location(at), op, left, right);
}

Analysed<Expression> ExpressionRules::binary_values(Location at,
                                                    BinaryOperator op,
                                                    Expression left,
                                                    Expression right)
{
    /* [over.match.oper]/2: "If either operand has a type that is a class
       or an enumeration, a user-defined operator function might be
       declared that implements this operator" (of an enumeration, not
       yet); an instantiation's has no syntax to name it by yet */
    if (left.type().as_class() || right.type().as_class())
        return context.not_yet(at, "temp.inst",
                               "an operator of a class operand in an "
                               "instantiation");
    InitializationRules initialization(context);
    auto a = initialization.pointer_value(left);
    if (!a)
        return a.failure();
    auto b = initialization.pointer_value(right);
    if (!b)
        return b.failure();
    Type x = a->type().unqualified();
    Type y = b->type().unqualified();
    Type null = Type::fundamental(FundamentalType::StdNullptrT);
    bool pointers = x.as_pointer() || y.as_pointer() || x == null || y == null;
    if (pointers && (compares(op) || op == BinaryOperator::Add ||
                     op == BinaryOperator::Subtract))
        return context.not_yet(at, "expr.add",
                               "an operator on a pointer operand");
    /* [expr.rel]/2, [expr.eq]/2: "The usual arithmetic conversions are
       performed on operands of arithmetic or enumeration type"; of a
       scoped enumeration [expr.arith.conv]/1.1: "no conversions are
       performed; if the other operand does not have the same type, the
       expression is ill-formed" (no other operator takes one) */
    if (x.is_scoped_enumeration() || y.is_scoped_enumeration()) {
        if (!compares(op) || !(x == y))
            return invalid_operands(at, left, right);
        return new (context) BinaryExpression(
            at, op, *a, *b, Type::fundamental(FundamentalType::Bool));
    }
    /* [expr.mul]/2: "the operands of % shall have integral or unscoped
       enumeration type"; [expr.shift]/1, [expr.bit.and]/1, [expr.xor]/1,
       [expr.or]/1 likewise; the others' "arithmetic" (an unscoped
       enumeration's values are promoted, [dcl.enum]/10) */
    ConversionRules conversions(context);
    Expression l = conversions.promote_enumeration(*a);
    Expression r = conversions.promote_enumeration(*b);
    x = l.type().unqualified();
    y = r.type().unqualified();
    bool integral_only = !compares(op) && op != BinaryOperator::Multiply &&
                         op != BinaryOperator::Divide &&
                         op != BinaryOperator::Add &&
                         op != BinaryOperator::Subtract;
    bool operands = x.is_integral() && y.is_integral();
    if (!integral_only)
        operands = x.is_arithmetic() && y.is_arithmetic();
    if (!operands)
        return invalid_operands(at, left, right);
    Type type = Type::fundamental(FundamentalType::Bool);
    if (op == BinaryOperator::ShiftLeft || op == BinaryOperator::ShiftRight) {
        /* [expr.shift]/1: "integral promotions are performed.  The type of
           the result is that of the promoted left operand." */
        FundamentalType promoted = conversions.promoted(l);
        l = conversions.integral(l, promoted);
        r = conversions.integral(r, conversions.promoted(r));
        type = Type::fundamental(promoted);
    } else {
        /* [expr.mul]/2 and the others: "The usual arithmetic conversions
           ([expr.arith.conv]) are performed on the operands and determine
           the type of the result."  (a comparison's is bool: [expr.rel]/6,
           [expr.eq]/3) */
        auto common = conversions.usual_arithmetic(l, r);
        if (!common)
            return common.failure();
        if (auto unmodelled = unmodelled_floating(common->fundamental_type()))
            return context.not_yet(at, "expr.arith.conv",
                                   unmodelled->operation);
        if (!compares(op))
            type = *common;
    }
    return new (context) BinaryExpression(at, op, l, r, type);
}

/* clang: "invalid operands to binary expression ('A' and 'B')", of the
   operands' types as written */
Failed ExpressionRules::invalid_operands(Location op, Expression left,
                                         Expression right)
{
    return context.ill_formed(op, "expr.compound",
                              "invalid operands to binary expression ('{}' "
                              "and '{}')",
                              left.type(), right.type());
}

} // namespace cplusplus::sema2

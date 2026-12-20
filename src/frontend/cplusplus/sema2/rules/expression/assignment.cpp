/*
 * assignment.cpp: [expr.ass], the simple and compound assignment
 * operators of a left operand of arithmetic or pointer type (the old
 * analysis's assignment-expression.cpp, its rules on sema2's model;
 * a class's assignment operator is overload resolution's, not yet here).
 */
#include "expressions.h"
#include "../initialization/initialization.h"

namespace cplusplus::sema2
{

/* [expr.ass]/1: "The assignment operator (=) and the compound assignment
   operators all group right-to-left"; of E1 op= E2, the op */
struct AssignmentOperator {
    bool known = false;
    Optional<BinaryOperator> compound;
};
static AssignmentOperator assignment_operator(SyntaxElement op)
{
    struct Spelling {
        PreprocessingOpOrPunc punctuator;
        BinaryOperator op;
    };
    static constexpr std::array spellings = {
        Spelling{.punctuator = PreprocessingOpOrPunc::StarEqual,
                 .op = BinaryOperator::Multiply},
        Spelling{.punctuator = PreprocessingOpOrPunc::SlashEqual,
                 .op = BinaryOperator::Divide},
        Spelling{.punctuator = PreprocessingOpOrPunc::PercentEqual,
                 .op = BinaryOperator::Remainder},
        Spelling{.punctuator = PreprocessingOpOrPunc::PlusEqual,
                 .op = BinaryOperator::Add},
        Spelling{.punctuator = PreprocessingOpOrPunc::MinusEqual,
                 .op = BinaryOperator::Subtract},
        Spelling{.punctuator = PreprocessingOpOrPunc::GreaterGreaterEqual,
                 .op = BinaryOperator::ShiftRight},
        Spelling{.punctuator = PreprocessingOpOrPunc::LessLessEqual,
                 .op = BinaryOperator::ShiftLeft},
        Spelling{.punctuator = PreprocessingOpOrPunc::AmpersandEqual,
                 .op = BinaryOperator::BitAnd},
        Spelling{.punctuator = PreprocessingOpOrPunc::CaretEqual,
                 .op = BinaryOperator::BitXor},
        Spelling{.punctuator = PreprocessingOpOrPunc::BarEqual,
                 .op = BinaryOperator::BitOr},
    };
    if (op.is(PreprocessingOpOrPunc::Equal))
        return {.known = true, .compound = none_value};
    for (const Spelling &s : spellings)
        if (op.is(s.punctuator))
            return {.known = true, .compound = s.op};
    return {};
}

/* [expr.ass]/1: "All require a modifiable lvalue as their left operand;
   their result is an lvalue referring to the left operand";
   [basic.lval]/10: "An lvalue is modifiable unless its type is
   const-qualified or is a function type" (and an array's elements are
   assigned one by one, never the array: clang's "array type 'T' is not
   assignable"); clang's messages */
Failed ExpressionRules::not_modifiable(SyntaxElement op, Expression left)
{
    Type type = left.type();
    if (!left.is_lvalue())
        return context.ill_formed(op, "expr.ass", "expression is not {}",
                                  "assignable");
    if (type.as_array())
        return context.ill_formed(op, "expr.ass",
                                  "array type '{}' is not assignable", type);
    if (type.as_function_type())
        return context.ill_formed(
            op, "expr.ass", "non-object type '{}' is not assignable", type);
    if (left.kind() == ExpressionKind::Name) {
        if (auto variable = left.named().as_variable()) {
            Failed failed = context.ill_formed(
                op, "expr.ass",
                "cannot assign to variable '{}' with const-qualified type "
                "'{}'",
                variable->name(), variable->type());
            context.note(variable->where(), "variable '{}' declared const here",
                         variable->name());
            return failed;
        }
    }
    return context.ill_formed(op, "expr.ass", "read-only variable is not {}",
                              "assignable");
}

/* [expr.ass]/2: "In simple assignment (=), the object referred to by the
   left operand is modified ([defns.access]) by replacing its value with
   the result of the right operand"; /3: "If the right operand is an
   expression, it is implicitly converted ([conv]) to the cv-unqualified
   type of the left operand";
   /6: "The behavior of an expression of the form E1 op= E2 is equivalent
   to E1 = E1 op E2 except that E1 is evaluated only once" */
Analysed<Expression> ExpressionRules::assignment(Assignment written)
{
    std::array<SyntaxElement, 3> parts{};
    uint32_t count = 0;
    for (SyntaxElement e : written.elements())
        if (count < 3)
            parts[count++] = e;
    AssignmentOperator op = assignment_operator(parts[1]);
    if (count != 3 || !op.known)
        return context.not_yet(written, "expr.ass", "this assignment");
    auto left = expression(parts[0]);
    if (!left)
        return left.failure();
    auto right = expression(parts[2]);
    if (!right)
        return right.failure();
    /* [over.match.oper]/1: an operand of class type may find an operator
       function */
    if (left->type().as_class() || right->type().as_class())
        return context.not_yet(parts[1], "over.match.oper",
                               "an assignment of an operand of class type");
    Type type = left->type();
    if (!left->is_lvalue() || type.is_const() || type.as_array() ||
        type.as_function_type())
        return not_modifiable(parts[1], *left);
    if (auto reference = type.as_reference())
        return context.not_yet(parts[1], "expr.ass",
                               "an assignment to a reference's type");
    Type target = type.unqualified();
    Location at = context.location(parts[1]);
    if (!op.compound) {
        InitializationRules initialization(
            context,
            {.kind = InitializedEntity::Kind::Assignment, .written = parts[1]});
        auto value = initialization.copy_initialize(target, *right);
        if (!value)
            return value.failure();
        return context.assignment(at, *left, *value, none_value);
    }
    /* [expr.ass]/6: "For += and -=, E1 shall either have arithmetic type
       or be a pointer to a possibly cv-qualified completely-defined object
       type.  In all other cases, E1 shall have arithmetic type." */
    Expression old = context.assigned(at, target);
    auto computed = binary_values(parts[1], *op.compound, old, *right);
    if (!computed)
        return computed.failure();
    InitializationRules initialization(context);
    auto value = initialization.copy_initialize(target, *computed);
    if (!value)
        return value.failure();
    return context.assignment(at, *left, *value, op.compound);
}

} // namespace cplusplus::sema2

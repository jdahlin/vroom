/*
 * binary-operators.cpp: [expr.mul], [expr.add], [expr.shift], [expr.rel],
 * [expr.eq], [expr.bit.and], [expr.xor], [expr.or]: the binary operators
 * of integral operands, which share their form (their constant values are
 * context/source.cpp's binary_value, their warnings initialization.cpp's
 * check_full_expression).
 */
#include "expressions.h"
#include "../overload/overloaded-address.h"
#include "../template/templates.h"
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
    Spelling{.punctuator = PreprocessingOpOrPunc::Spaceship,
             .op = BinaryOperator::ThreeWay},
};

/* the operator a punctuator spells, of the expression's form */
Optional<BinaryOperator> ExpressionRules::binary_operator(SyntaxElement op)
{
    for (const Spelling &s : binary_spellings)
        if (op.is(s.punctuator))
            return s.op;
    return none_value;
}

Optional<BinaryOperator>
ExpressionRules::binary_operator_of(PreprocessingOpOrPunc op)
{
    for (const Spelling &s : binary_spellings)
        if (s.punctuator == op)
            return s.op;
    return none_value;
}

/* the punctuator of the operator, its primary spelling */
PreprocessingOpOrPunc ExpressionRules::binary_token(BinaryOperator op)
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
    auto left = operand_of_target(parts.left);
    if (!left)
        return left.failure();
    auto right = operand_of_target(parts.right);
    if (!right)
        return right.failure();
    if (auto dependent =
            dependent_operation(parts.op, DependentForm::Binary,
                                static_cast<uint8_t>(*op), *left, *right))
        return *dependent;
    return binary_values(context.location(parts.op), *op, *left, *right);
}

Analysed<Expression> ExpressionRules::binary_values(Location at,
                                                    BinaryOperator op,
                                                    Expression left,
                                                    Expression right)
{
    /* [over.match.oper]/2: "If either operand has a type that is a class
       or an enumeration, a user-defined operator function might be
       declared that implements this operator" */
    if (overloadable(left) || overloadable(right)) {
        auto called = overloaded_operator(at, binary_token(op), left, right);
        if (!called)
            return called.failure();
        if (*called)
            return **called;
        if (Checked converted =
                built_in_converted(at, binary_token(op), left, right);
            !converted)
            return converted.failure();
        if (left.type().as_class() || right.type().as_class())
            return invalid_operands(at, left, right);
    }
    /* (no built-in operator's operand is a target of [over.over]/1) */
    for (Expression *operand : {&left, &right}) {
        if (operand->kind() != ExpressionKind::OverloadSet)
            continue;
        auto named = OverloadedAddress(context).without_target(*operand);
        if (!named)
            return named.failure();
        *operand = *named;
    }
    return built_in_binary(at, op, left, right);
}

Analysed<Expression> ExpressionRules::built_in_binary(Location at,
                                                      BinaryOperator op,
                                                      Expression left,
                                                      Expression right)
{
    bool vectors = left.type().as_vector() || right.type().as_vector();
    if (op == BinaryOperator::ThreeWay && !vectors)
        return three_way(at, left, right);
    InitializationRules initialization(context);
    auto a = initialization.pointer_value(left);
    if (!a)
        return a.failure();
    auto b = initialization.pointer_value(right);
    if (!b)
        return b.failure();
    if (vectors)
        return vector_binary(at, op, *a, *b);
    Type x = a->type().unqualified();
    Type y = b->type().unqualified();
    Type null = Type::fundamental(FundamentalType::StdNullptrT);
    if (x.as_member_pointer() || y.as_member_pointer())
        return member_pointer_comparison(at, op, *a, *b);
    bool pointers = x.as_pointer() || y.as_pointer() || x == null || y == null;
    if (pointers && (compares(op) || op == BinaryOperator::Add ||
                     op == BinaryOperator::Subtract))
        return pointer_operation(at, op, *a, *b);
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

/* (two types the same but for their cv-qualifiers; an array's are its
   elements') */
static bool same_unqualified(Type a, Type b)
{
    if (a.as_array() || b.as_array())
        return a == b;
    return a.unqualified() == b.unqualified();
}

/* [expr.eq]/3: a null pointer constant, of std::nullptr_t or integral */
static bool is_null(Expression e)
{
    return e.type().unqualified() ==
               Type::fundamental(FundamentalType::StdNullptrT) ||
           (e.type().is_integral() && e.is_null_pointer_constant());
}

/* [expr.type]/3: the composite pointer type of two pointers or a pointer
   and a null pointer constant, each operand converted to it (of pointers
   to the same type but for cv-qualifiers, or to void, so far) */
Analysed<Expression> ExpressionRules::pointer_operation(Location at,
                                                        BinaryOperator op,
                                                        Expression left,
                                                        Expression right)
{
    Type x = left.type().unqualified();
    Type y = right.type().unqualified();
    Type difference = Type::fundamental(context.difference_type());
    if (op == BinaryOperator::Add || op == BinaryOperator::Subtract) {
        /* [expr.add]/1: "For addition, either both operands shall have
           arithmetic or unscoped enumeration type, or one operand shall be
           a pointer to a completely-defined object type and the other
           shall have integral or unscoped enumeration type"; /2: of
           subtraction, the pointer first, or two pointers */
        Expression pointer = left;
        Expression integer = right;
        if (!x.as_pointer() && op == BinaryOperator::Add) {
            pointer = right;
            integer = left;
        }
        auto p = pointer.type().unqualified().as_pointer();
        if (!p)
            return invalid_operands(at, left, right);
        Type pointee = p->pointee();
        if (pointee.as_function_type())
            return context.ill_formed(at, "expr.add",
                                      "arithmetic on a pointer to the "
                                      "function type '{}'",
                                      pointee);
        if (pointee.is_void())
            return context.not_yet(at, "expr.add",
                                   "arithmetic on a "
                                   "pointer to void");
        /* [temp.inst]/2: the stride needs the pointee complete, a
           class template specialization's implicitly instantiated */
        if (Checked made = TemplateRules(context).complete(pointee); !made)
            return made.failure();
        Type element = pointee;
        while (auto inner = element.as_array()) {
            if (inner->is_variable())
                return context.not_yet(at, "ext:clang_vla",
                                       "arithmetic on a pointer to a "
                                       "variable length array");
            element = inner->element();
        }
        /* (a member class of a template's definition, defined later,
           [temp.dep.type]/9: measured for each specialization) */
        if (!context.layout(pointee) && !pointee.is_instantiation_dependent())
            return context.ill_formed(at, "expr.add",
                                      "arithmetic on a pointer to an "
                                      "incomplete type '{}'",
                                      pointee);
        /* /5: "When two pointer expressions P and Q are subtracted, the
           type of the result is an implementation-defined signed integral
           type; this type shall be the same type that is defined as
           std::ptrdiff_t" (SourceReader::difference_type) */
        if (op == BinaryOperator::Subtract && integer.type().as_pointer()) {
            auto q = integer.type().unqualified().as_pointer();
            if (!same_unqualified(q->pointee(), pointee))
                return invalid_operands(at, left, right);
            return new (context)
                BinaryExpression(at, op, pointer, integer, difference);
        }
        Type index = integer.type().unqualified();
        if (!index.is_integral() && !index.is_unscoped_enumeration())
            return invalid_operands(at, left, right);
        ConversionRules conversions(context);
        Expression promoted = conversions.promote_enumeration(integer);
        Expression offset =
            conversions.integral(promoted, context.difference_type());
        return new (context) BinaryExpression(at, op, pointer, offset,
                                              pointer.type().unqualified());
    }
    /* [expr.rel]/2, [expr.eq]/2: "The lvalue-to-rvalue, array-to-pointer,
       function-to-pointer, ... conversions are performed on both operands
       ... the composite pointer type"; [expr.eq]/3 a null pointer
       constant converts to the other pointer's type */
    Type boolean = Type::fundamental(FundamentalType::Bool);
    bool equality =
        op == BinaryOperator::Equal || op == BinaryOperator::NotEqual;
    /* [expr.eq]/3: two prvalues of std::nullptr_t compare equal */
    Type null = Type::fundamental(FundamentalType::StdNullptrT);
    if (equality && x == null && y == null)
        return new (context) BinaryExpression(at, op, left, right, boolean);
    if (x == null && y == null)
        return invalid_operands(at, left, right);
    if (is_null(left) && is_null(right))
        return context.not_yet(at, "expr.eq",
                               "a comparison of two null pointer constants");
    if (is_null(left) && y.as_pointer()) {
        if (!equality)
            return invalid_operands(at, left, right);
        Expression converted = new (context)
            ConversionExpression(left, y, ConversionKind::NullPointer);
        return new (context)
            BinaryExpression(at, op, converted, right, boolean);
    }
    if (is_null(right) && x.as_pointer()) {
        if (!equality)
            return invalid_operands(at, left, right);
        Expression converted = new (context)
            ConversionExpression(right, x, ConversionKind::NullPointer);
        return new (context) BinaryExpression(at, op, left, converted, boolean);
    }
    auto p = x.as_pointer();
    auto q = y.as_pointer();
    if (!p || !q)
        return invalid_operands(at, left, right);
    Type a = p->pointee();
    Type b = q->pointee();
    /* (pointers that differ in the cv-qualifiers of what they point to,
       or one to void: the same address compared) */
    bool same = same_unqualified(a, b) || a.is_void() || b.is_void();
    if (!same)
        return context.not_yet(at, "expr.type",
                               "a composite pointer type of distinct "
                               "pointees");
    return new (context) BinaryExpression(at, op, left, right, boolean);
}

/* [expr.sub]/1: "The expression E1[E2] is identical (by definition) to
   *((E1)+(E2))" (one operand an array or pointer, the other integral) */
Analysed<Expression> ExpressionRules::subscript_values(Location at,
                                                       Expression left,
                                                       Expression right)
{
    if (left.type().as_class() || right.type().as_class()) {
        if (left.type().as_class() && !has_conversions(left) &&
            !has_conversions(right))
            return object_subscript(at, left, right);
        if (left.type().as_class()) {
            auto called = overloaded_operator(
                at, PreprocessingOpOrPunc::LeftBracket, left, right);
            if (!called)
                return called.failure();
            if (*called)
                return **called;
        }
        /* [over.built]/14: a conversion function's pointer or index */
        if (Checked converted = built_in_converted(
                at, PreprocessingOpOrPunc::LeftBracket, left, right);
            !converted)
            return converted.failure();
        /* (clang's words) */
        if (left.type().as_class())
            return context.ill_formed(
                at, "over.sub",
                "type '{}' does not provide a subscript operator", left.type());
        if (right.type().as_class())
            return context.ill_formed(at, "expr.sub",
                                      "array subscript is not an integer");
    }
    if (left.type().as_vector())
        return vector_element(at, left, right);
    InitializationRules initialization(context);
    auto a = initialization.pointer_value(left);
    if (!a)
        return a.failure();
    auto b = initialization.pointer_value(right);
    if (!b)
        return b.failure();
    if (!a->type().as_pointer() && !b->type().as_pointer())
        return context.ill_formed(at, "expr.sub",
                                  "subscripted value is not an array or "
                                  "pointer");
    auto sum = pointer_operation(at, BinaryOperator::Add, *a, *b);
    if (!sum)
        return sum.failure();
    auto element = built_in_address_or_indirection(at, true, *sum);
    if (element && element->kind() == ExpressionKind::Indirection &&
        (left.type().as_array() || right.type().as_array()))
        context.mark_array_element(*element);
    /* [expr.sub]/1: "in the case of an array operand, the result is an
       lvalue if that operand is an lvalue and an xvalue otherwise" */
    if (!element || element->kind() != ExpressionKind::Indirection ||
        !((left.type().as_array() && !left.is_lvalue()) ||
          (right.type().as_array() && !right.is_lvalue())))
        return element;
    return new (context) Indirection(at, element->operand(), element->type(),
                                     ValueCategory::Xvalue);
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

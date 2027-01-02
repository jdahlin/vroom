/*
 * binary-operators.cpp: [expr.mul], [expr.add], [expr.shift], [expr.rel],
 * [expr.eq], [expr.bit.and], [expr.xor], [expr.or]: the binary operators
 * of integral operands, which share their form (their constant values are
 * context/source.cpp's binary_value, their warnings initialization.cpp's
 * check_full_expression).
 */
module;

#include <array>
#include <stdint.h>
#include "common/fail.h"

module cplusplus;

import :internal;
import :rules_expression;
import :rules_overload;
import :rules_template;
import :context;
import :rules_conversion;
import :rules_initialization;

extern "C++" {

namespace cplusplus::sema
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

/* the parts of an operation of the form left-operand op right-operand */
Optional<ExpressionRules::BinaryOperands>
ExpressionRules::binary_operands(SyntaxElement written)
{
    using Result = Optional<BinaryOperands>;
    if (written.is_token())
        return none_value;
    return syntax::Expression(written).visit(Overloaded{
        [](syntax::Expression) -> Result { return none_value; },
        [](MultiplicativeOperation e) -> Result { return operands_of(e); },
        [](AdditiveOperation e) -> Result { return operands_of(e); },
        [](ShiftOperation e) -> Result { return operands_of(e); },
        [](ThreeWayComparison e) -> Result { return operands_of(e); },
        [](RelationalOperation e) -> Result { return operands_of(e); },
        [](EqualityOperation e) -> Result { return operands_of(e); },
        [](AndOperation e) -> Result { return operands_of(e); },
        [](ExclusiveOrOperation e) -> Result { return operands_of(e); },
        [](InclusiveOrOperation e) -> Result { return operands_of(e); },
    });
}

/* [expr.mul]/2, [expr.add]/1, [expr.shift]/1, [expr.rel]/2, [expr.eq]/2,
   [expr.bit.and]/1, [expr.xor]/1, [expr.or]/1: what an operand of
   arithmetic type may be: an integral or floating-point one here; a
   pointer (of +, -, the relational and equality operators) is not in the
   model yet.  a + b + c + ... groups to the left, as deep as it is long:
   a loop, from the innermost operation out, not a recursion */
Analysed<Expression> ExpressionRules::binary_operation(BinaryOperands parts)
{
    ScratchFrame<BinaryOperands> outer(context.scratch);
    while (auto inner = binary_operands(parts.left)) {
        outer.append(parts);
        parts = *inner;
    }
    auto value = binary_operation(operand_of_target(parts.left), parts);
    for (uint32_t i = outer.size(); i-- > 0;) {
        if (value && value->kind() == ExpressionKind::Property)
            value = property_read(*value);
        value = binary_operation(value, outer[i]);
    }
    return value;
}

Analysed<Expression>
ExpressionRules::binary_operation(Analysed<Expression> left,
                                  BinaryOperands parts)
{
    auto op = binary_operator_of(syntax_operator(parts.kind, parts.op));
    if (!op)
        return context.not_yet(parts.op, "expr.compound", "this operator");
    auto right = operand_of_target(parts.right);
    if (auto poison = poisoned(left, right))
        return *poison;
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
    bool members = x.as_member_pointer() || y.as_member_pointer();
    if (members && !compares(op))
        return invalid_operands(at, left, right);
    /* [ext:clang_blocks]: block pointers are compared for equality */
    bool blocks =
        (op == BinaryOperator::Equal || op == BinaryOperator::NotEqual) &&
        (x.as_block_pointer() || y.as_block_pointer());
    bool pointers = members || blocks || x.as_pointer() || y.as_pointer() ||
                    x == null || y == null;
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
    /* [ext:gnu_complex]: complex numbers have no order */
    bool equality =
        op == BinaryOperator::Equal || op == BinaryOperator::NotEqual;
    if ((x.as_complex() || y.as_complex()) && !integral_only &&
        (!compares(op) || equality))
        operands = (x.is_arithmetic() || x.as_complex()) &&
                   (y.is_arithmetic() || y.as_complex());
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

/* [expr.add]/1, /2, /5: + and - of a pointer; the comparisons */
Analysed<Expression> ExpressionRules::pointer_operation(Location at,
                                                        BinaryOperator op,
                                                        Expression left,
                                                        Expression right)
{
    Type x = left.type().unqualified();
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
        /* [impl.clang]: the GNU arithmetic on void* is an error in C++ */
        if (pointee.is_void()) {
            if (op == BinaryOperator::Subtract && integer.type().as_pointer())
                return context.ill_formed(at, "expr.add",
                                          "arithmetic on pointers to void");
            return context.ill_formed(at, "expr.add",
                                      "arithmetic on a pointer to void");
        }
        /* [temp.inst]/2: the stride needs the pointee complete, a
           class template specialization's implicitly instantiated */
        if (Checked made = TemplateRules(context).complete(pointee); !made)
            return made.failure();
        /* (a member class of a template's definition, defined later,
           [temp.dep.type]/9: measured for each specialization) */
        if (!context.layout(pointee) && !pointee.is_instantiation_dependent() &&
            !pointee.is_variably_sized())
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
        Expression sum = new (context) BinaryExpression(
            at, op, pointer, offset, pointer.type().unqualified());
        /* [expr.sub]/1: "The expression E1 is sequenced before the
           expression E2", E2 the pointer too ([impl.clang]: of a sum
           likewise) */
        if (!x.as_pointer())
            context.mark_right_first(sum);
        return sum;
    }
    return pointer_comparison(at, op, left, right);
}

/* [expr.rel]/3, [expr.eq]/3, /4: == != of pointers, pointers to members
   and std::nullptr_t, and < > <= >= of pointers, brought to their
   composite pointer type ([expr.type]/3) */
Analysed<Expression> ExpressionRules::pointer_comparison(Location at,
                                                         BinaryOperator op,
                                                         Expression left,
                                                         Expression right)
{
    Type x = left.type().unqualified();
    Type y = right.type().unqualified();
    Type boolean = Type::fundamental(FundamentalType::Bool);
    bool equality =
        op == BinaryOperator::Equal || op == BinaryOperator::NotEqual;
    if (!equality) {
        /* /2: "The converted operands shall have arithmetic, enumeration,
           or pointer type": no null pointer conversion applies (DR583) */
        if (x.as_pointer() && is_null_pointer_operand(right) &&
            !y.as_pointer() &&
            y != Type::fundamental(FundamentalType::StdNullptrT))
            return context.ill_formed(at, "expr.rel",
                                      "ordered comparison between pointer "
                                      "and zero ('{}' and '{}')",
                                      left.type(), right.type());
        if (y.as_pointer() && is_null_pointer_operand(left) &&
            !x.as_pointer() &&
            x != Type::fundamental(FundamentalType::StdNullptrT))
            return context.ill_formed(at, "expr.rel",
                                      "ordered comparison between pointer "
                                      "and zero ('{}' and '{}')",
                                      left.type(), right.type());
        if (!x.as_pointer() || !y.as_pointer())
            return uncompared(at, left, right);
    }
    /* [impl.clang]: a function pointer is compared for equality with a
       void pointer, converted to it */
    if (equality && !context.is_trapping() && x.as_pointer() &&
        y.as_pointer()) {
        Type a = x.as_pointer()->pointee();
        Type b = y.as_pointer()->pointee();
        if (a.is_void() && b.as_function_type()) {
            right = new (context)
                ConversionExpression(right, x, ConversionKind::Pointer);
            y = x;
        } else if (b.is_void() && a.as_function_type()) {
            left = new (context)
                ConversionExpression(left, y, ConversionKind::Pointer);
            x = y;
        }
    }
    bool pointer = x.as_pointer() || y.as_pointer() || x.as_member_pointer() ||
                   y.as_member_pointer() || x.as_block_pointer() ||
                   y.as_block_pointer() ||
                   x == Type::fundamental(FundamentalType::StdNullptrT) ||
                   y == Type::fundamental(FundamentalType::StdNullptrT);
    Optional<Type> composite;
    if (pointer) {
        auto made = composite_converted(at, left, right);
        if (!made)
            return made.failure();
        composite = *made;
    }
    if (!composite)
        return uncompared(at, left, right);
    return new (context) BinaryExpression(at, op, left, right, boolean);
}

/* the operands of a comparison that has no composite type, as clang words
   it */
Failed ExpressionRules::uncompared(Location at, Expression left,
                                   Expression right)
{
    Type x = left.type().unqualified();
    Type y = right.type().unqualified();
    bool x_pointer = x.as_pointer() || x.as_member_pointer();
    bool y_pointer = y.as_pointer() || y.as_member_pointer();
    if (x_pointer && y_pointer)
        return context.ill_formed(at, "expr.type",
                                  "comparison of distinct pointer types "
                                  "('{}' and '{}')",
                                  x, y);
    Type other = y;
    if (y.as_pointer())
        other = x;
    bool number = other.is_integral() || other.is_unscoped_enumeration();
    if ((x.as_pointer() || y.as_pointer()) && number)
        return context.ill_formed(at, "expr.type",
                                  "comparison between pointer and integer "
                                  "('{}' and '{}')",
                                  x, y);
    return invalid_operands(at, left, right);
}

/* [expr.type]/3: `left` and `right` converted to their composite pointer
   type, which is the answer; none when there is none */
Analysed<Optional<Type>> ExpressionRules::composite_converted(Location at,
                                                              Expression &left,
                                                              Expression &right)
{
    auto composite = composite_pointer_type(context, left, right);
    if (!composite || !*composite)
        return composite;
    InitializationRules initialization(
        context, {.kind = InitializedEntity::Kind::Variable, .place = at});
    auto l = initialization.copy_initialize(**composite, left);
    if (!l)
        return l.failure();
    auto r = initialization.copy_initialize(**composite, right);
    if (!r)
        return r.failure();
    left = *l;
    right = *r;
    return composite;
}

/* [expr.sub]/1: "The expression E1[E2] is identical (by definition) to
   *((E1)+(E2))" (one operand an array or pointer, the other integral) */
Analysed<Expression> ExpressionRules::subscript_values(Location at,
                                                       Expression left,
                                                       Expression right)
{
    if (left.kind() == ExpressionKind::Property)
        return property_subscripted(left, right);
    if (left.type().as_class() || right.type().as_class()) {
        /* ([temp.inst]/2: whether a class has a conversion function needs its definition) */
        for (Type operand : {left.type(), right.type()})
            if (Checked made = TemplateRules(context).complete(operand); !made)
                return made.failure();
        if (left.type().as_class() && !has_conversions(left) &&
            !has_conversions(right))
            return object_subscript(at, left, right);
        /* [temp.dep]/1: an operand of the current instantiation: as in
           waits_for_instantiation */
        if (associates_current_instantiation(left.type()) ||
            associates_current_instantiation(right.type())) {
            ScratchFrame<Expression> operands(context.scratch);
            operands.append(left);
            operands.append(right);
            return made_dependent(at, DependentForm::Subscript, 0,
                                  operands.span(), none_value);
        }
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
    if (!element || element->kind() != ExpressionKind::Indirection)
        return element;
    /* [expr.sub]/1: "in the case of an array operand, the result is an
       lvalue if that operand is an lvalue and an xvalue otherwise" */
    if ((left.type().as_array() && !left.is_lvalue()) ||
        (right.type().as_array() && !right.is_lvalue()))
        element = Expression(new (context) Indirection(
            at, element->operand(), element->type(), ValueCategory::Xvalue));
    context.mark_subscript(*element);
    if (left.type().as_array() || right.type().as_array())
        context.mark_array_element(*element);
    return element;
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

} // namespace cplusplus::sema

} // extern "C++"

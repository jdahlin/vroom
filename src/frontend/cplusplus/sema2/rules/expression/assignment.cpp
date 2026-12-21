/*
 * assignment.cpp: [expr.ass], the simple and compound assignment
 * operators of a left operand of arithmetic or pointer type (the old
 * analysis's assignment-expression.cpp, its rules on sema2's model;
 * a class's assignment operator is overload resolution's, not yet here).
 */
#include "expressions.h"
#include "../../context/expression-nodes.h"
#include "../initialization/initialization.h"

namespace cplusplus::sema2
{

/* [expr.ass]/1: "The assignment operator (=) and the compound assignment
   operators all group right-to-left"; of E1 op= E2, the op */
struct AssignmentOperator {
    bool known = false;
    Optional<BinaryOperator> compound;
    PreprocessingOpOrPunc token = PreprocessingOpOrPunc::Equal;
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
            return {.known = true, .compound = s.op, .token = s.punctuator};
    return {};
}

/* [class.copy.assign]/1: "A user-declared copy assignment operator
   X::operator= is a non-static non-template member function of class X
   with exactly one parameter of type X, X&, const X&,
   volatile X&, or const volatile X&"; /3: a move assignment operator's
   is X&& (any cv): either suppresses or deletes the implicit copy
   assignment operator (/2), the one overload resolution would choose for
   an operand of the class's type */
static bool copy_or_move_assignment(Function f, Class c)
{
    if (f.parameters().size() != 1)
        return false;
    Type type = (*f.parameters().begin()).type;
    if (auto reference = type.as_reference())
        type = reference->referred();
    return type.as_class() && *type.as_class() == c;
}

/* the class's own assignment operator functions: how many, and how many
   of them copy or move */
struct DeclaredAssignments {
    uint32_t any = 0;
    uint32_t copy_or_move = 0;
};

static DeclaredAssignments declared_assignments(Class c)
{
    DeclaredAssignments counted;
    Name name = Name::operator_of(PreprocessingOpOrPunc::Equal);
    for (Declaration d : c.members()) {
        auto f = d.as_function();
        if (!f || !(f->name() == name))
            continue;
        counted.any++;
        if (copy_or_move_assignment(*f, c))
            counted.copy_or_move++;
    }
    return counted;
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
    /* (clang names the variable a member's const comes from: of s.m,
       s; of p->m, the pointer p) */
    Expression root = left;
    while (root.kind() == ExpressionKind::Member) {
        root = root.object();
        if (root.kind() == ExpressionKind::Indirection)
            root = root.operand();
        if (root.kind() == ExpressionKind::LvalueToRvalue)
            root = root.operand();
    }
    if (root.kind() == ExpressionKind::Name) {
        if (auto variable = root.named().as_variable()) {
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
    syntax::AssignmentParts parts = syntax::assignment_parts(written);
    if (!parts.op)
        return context.not_yet(written, "expr.ass", "this assignment");
    AssignmentOperator op = assignment_operator(parts.op);
    if (!op.known)
        return context.not_yet(written, "expr.ass", "this assignment");
    auto left = expression(parts.left);
    if (!left)
        return left.failure();
    auto right = expression(parts.right);
    if (!right)
        return right.failure();
    /* [over.match.oper]/2: an operand of class type may find an operator
       function; of a class, a simple assignment its copy assignment
       operator when the class declares none that could be chosen
       instead */
    if (left->type().as_class() || right->type().as_class()) {
        DeclaredAssignments declared;
        if (auto c = left->type().as_class())
            declared = declared_assignments(*c);
        bool implicit =
            !op.compound && left->type().as_class() &&
            left->type().unqualified() == right->type().unqualified() &&
            !declared.copy_or_move;
        if (implicit)
            return class_assignment(parts.op, *left, *right);
        if (!op.compound && left->type().as_class() && !declared.any)
            return context.not_yet(parts.op, "over.match.oper",
                                   "an assignment of an operand of class "
                                   "type");
        auto called = overloaded_operator(parts.op, op.token, *left, *right);
        if (!called)
            return called.failure();
        if (*called)
            return **called;
        return context.not_yet(parts.op, "over.match.oper",
                               "an assignment of an operand of class type");
    }
    Type type = left->type();
    if (!left->is_lvalue() || type.is_const() || type.as_array() ||
        type.as_function_type())
        return not_modifiable(parts.op, *left);
    if (auto reference = type.as_reference())
        return context.not_yet(parts.op, "expr.ass",
                               "an assignment to a reference's type");
    Type target = type.unqualified();
    Location at = context.location(parts.op);
    /* [expr.ass]/1: "The right operand is sequenced before the left
       operand": its value apart, computed first */
    auto operand = InitializationRules(context).pointer_value(*right);
    if (!operand)
        return operand.failure();
    if (!op.compound) {
        InitializationRules initialization(
            context,
            {.kind = InitializedEntity::Kind::Assignment, .written = parts.op});
        auto value = initialization.copy_initialize(target, *operand);
        if (!value)
            return value.failure();
        return new (context)
            AssignmentExpression(at, *left, *operand, *value, none_value);
    }
    /* [expr.ass]/6: "For += and -=, E1 shall either have arithmetic type
       or be a pointer to a possibly cv-qualified completely-defined object
       type.  In all other cases, E1 shall have arithmetic type." */
    Expression old = new (context) AssignedValue(at, target);
    auto computed = binary_values(parts.op, *op.compound, old, *operand);
    if (!computed)
        return computed.failure();
    InitializationRules initialization(context);
    auto value = initialization.copy_initialize(target, *computed);
    if (!value)
        return value.failure();
    return new (context)
        AssignmentExpression(at, *left, *operand, *value, op.compound);
}

/* [class.copy.assign]/7: "A defaulted copy/move assignment operator for
   class X is defined as deleted if X has: ... a non-static data member of
   const non-class type (or array thereof), or a non-static data member of
   reference type, or a direct non-static data member of class type M (or
   array thereof) ... that cannot be copied/moved" */
static bool deleted_assignment(Class class_)
{
    for (Declaration d : class_.members()) {
        auto member = d.as_data_member();
        if (!member)
            continue;
        Type type = member->type();
        while (auto array = type.as_array())
            type = array->element();
        if (type.as_reference())
            return true;
        if (auto inner = type.as_class()) {
            if (deleted_assignment(*inner))
                return true;
        } else if (type.is_const()) {
            return true;
        }
    }
    return false;
}

/* [over.ass]/1: "A simple assignment operator function shall be a
   non-static member function."; [class.copy.assign]/2: one the class does
   not declare is declared implicitly, X& X::operator=(const X&), and
   (when the class declares no copy or move assignment operator of its
   own) that one is chosen for an operand of the class's type.
   It is trivial (/9: not user-provided, no virtual function, every
   member's trivial), so /12's memberwise assignment copies the object's
   bytes.  Its parameter, const X&, is bound to the right operand
   ([dcl.init.ref]/5: a glvalue as it is, a prvalue's materialized
   temporary): the Assignment's value is that glvalue, whose bytes the
   copy reads after both operands are evaluated */
Analysed<Expression> ExpressionRules::class_assignment(SyntaxElement op,
                                                       Expression left,
                                                       Expression right)
{
    Type type = left.type();
    if (!left.is_lvalue() || type.is_const())
        return context.not_yet(op, "over.match.oper",
                               "an assignment to a const object or an rvalue "
                               "of class type");
    /* (X& X::operator=(const X&) is not volatile-qualified) */
    if (type.is_volatile())
        return context.not_yet(op, "class.copy.assign",
                               "an assignment to a volatile object of class "
                               "type");
    /* [class.copy.assign]/2: "If the class definition declares a move
       constructor or move assignment operator, the implicitly declared
       copy assignment operator is defined as deleted" */
    if (type.as_class()->deleting_move_constructor())
        return context.not_yet(op, "class.copy.assign",
                               "a deleted copy assignment operator");
    /* [class.copy.assign]/7.2, /7.3: a non-static data member of const non-class type
       or of reference type, with clang's messages; one of a class whose
       own copy assignment is deleted is refused */
    for (Declaration d : type.as_class()->members()) {
        auto member = d.as_data_member();
        if (!member)
            continue;
        Type member_type = member->type();
        bool reference = member_type.as_reference().has_value();
        Type element = member_type;
        while (auto array = element.as_array())
            element = array->element();
        bool constant = !element.as_class() && element.is_const();
        if (!reference && !constant)
            continue;
        Failed failed = context.ill_formed(
            op, "class.copy.assign",
            "object of type '{}' cannot be assigned because its copy "
            "assignment operator is implicitly deleted",
            type.unqualified());
        if (reference)
            context.note(d.where(),
                         "copy assignment operator of '{}' is implicitly "
                         "deleted because field '{}' is of reference type "
                         "'{}'",
                         type.unqualified(), d.name(), member_type);
        else
            context.note(d.where(),
                         "copy assignment operator of '{}' is implicitly "
                         "deleted because field '{}' is of const-qualified "
                         "type '{}'",
                         type.unqualified(), d.name(), member_type);
        return failed;
    }
    if (deleted_assignment(*type.as_class()))
        return context.not_yet(op, "class.copy.assign",
                               "a deleted copy assignment operator");
    Type parameter = context.reference_to(
        context.qualified(type.unqualified(), CvQualifiers{.const_ = true}),
        true);
    auto bound = InitializationRules(context).bind_reference(
        *parameter.as_reference(), right);
    if (!bound)
        return bound.failure();
    return new (context)
        AssignmentExpression(op, left, right, *bound, none_value);
}

} // namespace cplusplus::sema2

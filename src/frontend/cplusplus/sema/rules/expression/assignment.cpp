/*
 * assignment.cpp: [expr.ass], the simple and compound assignment
 * operators of a left operand of arithmetic or pointer type (the old
 * analysis's assignment-expression.cpp, its rules on sema's model;
 * a class's assignment operator is overload resolution's, not yet here).
 */
module;

#include <stddef.h>
#include <array>
#include <stdint.h>
#include <string_view>

module cplusplus;

import :internal;
import :rules_overload;
import :rules_expression;
import :context;
import :rules_class;
import :rules_template;
import :rules_initialization;

extern "C++" {

namespace cplusplus::sema
{

/* [expr.ass]/1: "The assignment operator (=) and the compound assignment
   operators all group right-to-left"; of E1 op= E2, the op */
struct AssignmentOperator {
    bool known = false;
    Optional<BinaryOperator> compound;
};
struct CompoundSpelling {
    PreprocessingOpOrPunc punctuator;
    BinaryOperator op;
};
static constexpr std::array compound_spellings = {
    CompoundSpelling{.punctuator = PreprocessingOpOrPunc::StarEqual,
                     .op = BinaryOperator::Multiply},
    CompoundSpelling{.punctuator = PreprocessingOpOrPunc::SlashEqual,
                     .op = BinaryOperator::Divide},
    CompoundSpelling{.punctuator = PreprocessingOpOrPunc::PercentEqual,
                     .op = BinaryOperator::Remainder},
    CompoundSpelling{.punctuator = PreprocessingOpOrPunc::PlusEqual,
                     .op = BinaryOperator::Add},
    CompoundSpelling{.punctuator = PreprocessingOpOrPunc::MinusEqual,
                     .op = BinaryOperator::Subtract},
    CompoundSpelling{.punctuator = PreprocessingOpOrPunc::GreaterGreaterEqual,
                     .op = BinaryOperator::ShiftRight},
    CompoundSpelling{.punctuator = PreprocessingOpOrPunc::LessLessEqual,
                     .op = BinaryOperator::ShiftLeft},
    CompoundSpelling{.punctuator = PreprocessingOpOrPunc::AmpersandEqual,
                     .op = BinaryOperator::BitAnd},
    CompoundSpelling{.punctuator = PreprocessingOpOrPunc::CaretEqual,
                     .op = BinaryOperator::BitXor},
    CompoundSpelling{.punctuator = PreprocessingOpOrPunc::BarEqual,
                     .op = BinaryOperator::BitOr},
};

/* the operator's token: = or one of the compound ones */
static PreprocessingOpOrPunc assignment_token(Optional<BinaryOperator> compound)
{
    if (compound)
        for (const CompoundSpelling &s : compound_spellings)
            if (s.op == *compound)
                return s.punctuator;
    return PreprocessingOpOrPunc::Equal;
}

static AssignmentOperator assignment_operator(PreprocessingOpOrPunc op)
{
    if (op == PreprocessingOpOrPunc::Equal)
        return {.known = true, .compound = none_value};
    for (const CompoundSpelling &s : compound_spellings)
        if (op == s.punctuator)
            return {.known = true, .compound = s.op};
    return {};
}

/* [expr.prim.fold]/1: an assignment operator as a fold-operator */
Optional<FoldOperator> ExpressionRules::assignment_fold(SyntaxElement op)
{
    AssignmentOperator found =
        assignment_operator(syntax_operator(SyntaxKind::FoldExpression, op));
    if (!found.known)
        return none_value;
    uint8_t compound = 0;
    if (found.compound)
        compound =
            static_cast<uint8_t>(static_cast<uint8_t>(*found.compound) + 1);
    return FoldOperator{.form = DependentForm::Assignment, .op = compound};
}

/* [impl.clang]: what a computed value is converted to before it is stored
   in an object of type `target`: of an _Atomic complex object the complex
   type, which an assignment stores and no conversion makes atomic */
static Type computed_type(Type target)
{
    if (target.as_atomic() && target.atomic_value().as_complex())
        return target.atomic_value();
    return target;
}

Expression ExpressionRules::stored_value(Type target, Expression value)
{
    if (computed_type(target) == target ||
        value.type().unqualified() == target.unqualified())
        return value;
    return {new (context) ConversionExpression(value, target.unqualified(),
                                               ConversionKind::ToAtomic)};
}

/* [expr.ass]/1: "All require a modifiable lvalue as their left operand;
   their result is an lvalue referring to the left operand";
   [basic.lval]/10: "An lvalue is modifiable unless its type is
   const-qualified or is a function type" (and an array's elements are
   assigned one by one, never the array: clang's "array type 'T' is not
   assignable"); clang's messages */
Failed ExpressionRules::not_modifiable(Location op, Expression left)
{
    Type type = left.type();
    if (scalar_imaginary_part(left))
        return context.not_yet(op, "ext:gnu_complex",
                               "an assignment to __imag__ of a real value");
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
    if (root.kind() == ExpressionKind::Indirection)
        root = root.operand();
    if (root.kind() == ExpressionKind::Call ||
        root.kind() == ExpressionKind::MemberCall) {
        Function called = root.called();
        Failed failed = context.ill_formed(
            op, "expr.ass",
            "cannot assign to return value because function '{}' returns a "
            "const value",
            called.name());
        context.note(called.where(),
                     "function '{}' which returns const-qualified type '{}' "
                     "declared here",
                     called.name(), called.declared_return_type());
        return failed;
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
    AssignmentOperator op =
        assignment_operator(syntax_operator(written.kind(), parts.op));
    if (!op.known)
        return context.not_yet(written, "expr.ass", "this assignment");
    auto left = place_operand(parts.left);
    auto right = InitializationRules(context).clause(parts.right);
    if (auto poison = poisoned(left, right))
        return *poison;
    uint8_t compound = 0;
    if (op.compound)
        compound = static_cast<uint8_t>(static_cast<uint8_t>(*op.compound) + 1);
    if (auto dependent = dependent_operation(
            parts.op, DependentForm::Assignment, compound, *left, *right))
        return *dependent;
    return assignment_values(context.location(parts.op), op.compound, *left,
                             *right);
}

/* [expr.ass]/2-/6 of analysed operands */
Analysed<Expression>
ExpressionRules::assignment_values(Location at,
                                   Optional<BinaryOperator> compound,
                                   Expression left, Expression right)
{
    if (left.kind() == ExpressionKind::Property)
        return property_assignment(at, compound, left, right);
    /* [over.over]/1: the target can be "the left side of an assignment" */
    if (!compound && OverloadedAddress::to_resolve(right, left.type())) {
        auto chosen = OverloadedAddress(context).resolved(right, left.type());
        if (!chosen)
            return chosen.failure();
        right = *chosen;
    }
    /* [over.match.oper]/2: an operand of class type may find an operator
       function; a simple assignment to one, an assignment operator of its
       class */
    if (overloadable(left) || (compound && overloadable(right)) ||
        right.type().as_class()) {
        /* (/8: a braced-init-list initializes the operator's parameter) */
        if (!compound && left.type().as_class())
            return class_assignment(at, left, right);
        /* (a compound assignment alone has a non-member candidate of an
           enumeration: [over.ass]/1) */
        Analysed<Optional<Expression>> called{Optional<Expression>()};
        if (compound)
            called = overloaded_operator(at, assignment_token(compound), left,
                                         right);
        if (!called)
            return called.failure();
        if (*called)
            return **called;
        if (compound)
            if (Checked converted = built_in_converted(
                    at, assignment_token(compound), left, right);
                !converted)
                return converted.failure();
        /* [over.match.oper]/4: no built-in candidate takes a class left
           operand, and a right one of class type that converts to none
           (built_in_converted) is no operand */
        if (compound && left.type().as_class())
            return context.ill_formed(
                at, "over.match.oper", "no viable overloaded '{}'",
                preprocessing_op_or_punc_spelling(assignment_token(compound)));
        if (compound && right.type().as_class())
            return context.ill_formed(
                at, "over.match.oper",
                "invalid operands to binary expression ('{}' and '{}')",
                left.type(), right.type());
    }
    Type type = left.type();
    /* [impl.clang]: v.xy = e assigns to the lanes named */
    if (left.kind() == ExpressionKind::VectorOperation &&
        left.vector_operator() == VectorOperator::Swizzle)
        return context.not_yet(at, "ext:clang_ext_vector_type",
                               "an assignment to several vector components");
    if (!left.is_lvalue() || type.is_const() || type.as_array() ||
        type.as_function_type())
        return not_modifiable(at, left);
    if (auto reference = type.as_reference())
        return context.not_yet(at, "expr.ass",
                               "an assignment to a reference's type");
    Type target = type.unqualified();
    /* /8: "The meaning of x = {v}, where T is the scalar type of the
       expression x, is that of x = T{v}.  The meaning of x = {} is
       x = T{}" (clang: of x op= {v} likewise) */
    if (right.kind() == ExpressionKind::BracedList) {
        auto made = InitializationRules(
                        context, {.kind = InitializedEntity::Kind::Temporary,
                                  .place = at})
                        .list_initialize(target, right, false);
        if (!made)
            return made.failure();
        right = *made;
    }
    /* [expr.ass]/1: "The right operand is sequenced before the left
       operand": its value apart, computed first */
    if (!compound && right.type().as_class()) {
        /* (by its conversion function, a part of the right operand) */
        InitializationRules conversion(
            context,
            {.kind = InitializedEntity::Kind::Assignment, .place = at});
        auto converted = conversion.copy_initialize(target, right);
        if (!converted)
            return converted.failure();
        right = *converted;
    }
    auto operand = InitializationRules(context).pointer_value(right);
    if (!operand)
        return operand.failure();
    /* (simple and compound alike: a conversion that fails is reported
       as the assignment's, at its operator) */
    InitializationRules initialization(
        context, {.kind = InitializedEntity::Kind::Assignment, .place = at});
    if (!compound) {
        Type to = target;
        if (right.type().as_atomic())
            to = computed_type(target);
        /* (the string literal itself, before it is a pointer) */
        Expression source = *operand;
        if (writable_string(right, to))
            source = right;
        auto value = initialization.copy_initialize(to, source);
        if (!value)
            return value.failure();
        return new (context) AssignmentExpression(
            at, left, *operand, stored_value(target, *value), none_value);
    }
    /* [expr.ass]/6: "For += and -=, E1 shall either have arithmetic type
       or be a pointer to a possibly cv-qualified completely-defined object
       type.  In all other cases, E1 shall have arithmetic type." */
    /* [impl.clang]: an atomic pointer takes no += or -= */
    if (target.as_atomic() && target.atomic_value().as_pointer())
        return invalid_operands(at, left, *operand);
    Expression old = new (context) AssignedValue(at, target.loaded_type());
    auto computed = built_in_binary(at, *compound, old, *operand);
    if (!computed)
        return computed.failure();
    /* [ext:clang_float16]: a compound assignment to a __bf16 computed as
       _Float16 is converted back, which no conversion does otherwise */
    Optional<Expression> value;
    if (target.fundamental_type() == FundamentalType::Bfloat16 &&
        computed->type().fundamental_type() == FundamentalType::Float16)
        value = Expression(new (context) ConversionExpression(
            *computed, target, ConversionKind::FloatingConversion));
    else {
        auto converted =
            initialization.copy_initialize(computed_type(target), *computed);
        if (!converted)
            return converted.failure();
        value = stored_value(target, *converted);
    }
    return new (context)
        AssignmentExpression(at, left, *operand, *value, compound);
}

/* [over.ass]/1: E1 = E2 of a class: its member functions operator= are
   the candidates, the implicit ones among them ([class.copy.assign]/2, /4;
   /8: "Because a copy/move assignment operator is implicitly declared for a
   class if not declared by the user, a base class copy/move assignment
   operator is always hidden by the corresponding assignment operator of a
   derived class").  A trivial one copies the object's bytes (/9, /12): an
   Assignment, whose value is the glvalue its parameter is bound to, read
   after both operands are evaluated */
Analysed<Expression> ExpressionRules::class_assignment(Location at,
                                                       Expression left,
                                                       Expression right,
                                                       bool qualified,
                                                       Optional<Class> base_of)
{
    Type type = left.type();
    Class c = *type.as_class();
    if (Checked complete = TemplateRules(context).complete(c); !complete)
        return complete.failure();
    if (c.is_pattern()) {
        ScratchFrame<Expression> both(context.scratch);
        both.append(left);
        both.append(right);
        return made_dependent(at, DependentForm::Assignment, 0, both.span(),
                              none_value);
    }
    if (left.is_prvalue())
        left = new (context) Materialize(left);
    SpecialMemberRules special(context);
    /* (the parameter of the implicit one: const X&) */
    bool same = right.type().as_class() && *right.type().as_class() == c;
    if (same && special.is_plain(c) && !type.qualifiers().any() &&
        !right.type().is_volatile())
        return trivial_assignment(at, left, right,
                                  type.qualified({.const_ = true}));
    special.declare_copies(c);
    Name name = Name::operator_of(PreprocessingOpOrPunc::Equal);
    ScratchFrame<Expression> operands(context.scratch);
    operands.append(left);
    operands.append(right);
    ScratchFrame<Expression> arguments(context.scratch);
    arguments.append(right);
    auto found = MemberLookupRules(context).lookup(c, name, at);
    if (!found)
        return found.failure();
    OverloadResolution resolution(context, at, name, operands);
    resolution.operands();
    if (Checked considered = CandidateFunctions(context, arguments, left)
                                 .consider(resolution, found->found);
        !considered)
        return considered.failure();
    OverloadResolution::Attempt attempt(resolution);
    auto best = resolution.best_viable_function(attempt);
    if (!best)
        return best.failure();
    /* P0847R7: the object is its first argument, as an operand of a
       non-member function */
    if (best->has_explicit_object())
        return operator_call(at, resolution.chosen(), operands,
                             attempt.sequences);
    AccessRules access(context);
    if (!base_of || !access.subobject_member_usable(*base_of, *best, true))
        if (Checked checked = access.accessible(
                at, *best, c, resolution.chosen().introduction);
            !checked)
            return checked.failure();
    Type parameter = (*best->parameters().begin()).type;
    if (best->is_defaulted() && best->is_trivial() && !best->is_virtual() &&
        !InitializationRules(context).call_measured(*best))
        /* ([namespace.udecl]: a base's may be, of the base subobject) */
        return trivial_assignment(at, to_member_class(left, *best), right,
                                  parameter);
    ScratchFrame<Type> parameters(context.scratch);
    parameters.append(parameter);
    ScratchFrame<SyntaxElement> written(context.scratch);
    ScratchFrame<Expression> converted(context.scratch);
    auto passed =
        pass_arguments(SyntaxElement(), at, parameters, arguments, written,
                       attempt.sequences, 1, &converted, *best);
    if (!passed)
        return passed.failure();
    Expression object = to_member_class(left, *best);
    if (Checked checked =
            EnableIfRules(context).diagnose(at, *best, converted, object);
        !checked)
        return checked.failure();
    Expression pointer = new (context) AddressOf(object.where(), object);
    Expression call = new (context)
        MemberCall(at, *best, pointer, converted, qualified, true);
    context.mark_operator_syntax(call, false);
    if (best->constexpr_kind() != ConstexprKind::Consteval)
        return call;
    return ConstantExpressionRules(context).immediate(at, call, *best);
}

/* [class.copy.assign]/9, /12: the bytes of `right`, bound to a parameter of
   type `parameter` (or a reference to it), copied to `left` */
Analysed<Expression> ExpressionRules::trivial_assignment(Location at,
                                                         Expression left,
                                                         Expression right,
                                                         Type parameter)
{
    if (!parameter.as_reference())
        parameter = context.reference_to(parameter, true);
    auto bound = InitializationRules(context).bind_reference(
        *parameter.as_reference(), right);
    if (!bound)
        return bound.failure();
    return new (context)
        AssignmentExpression(at, left, *bound, *bound, none_value);
}

/* [expr.pre.incr]/1: "The operand of prefix ++ is modified by adding 1.
   The operand shall be a modifiable lvalue.  The type of the operand
   shall be an arithmetic type other than cv bool, or a pointer to a
   completely-defined object type. ... The result is the updated operand;
   it is an lvalue ...  The expression ++x is equivalent to x+=1."  /2:
   "The operand of prefix -- is modified by subtracting 1."
   [expr.post.incr]/1: "The value of a postfix ++ expression is the value
   of its operand. ... The result is a prvalue."  /2: postfix -- */
Analysed<Expression> ExpressionRules::increment(SyntaxElement op,
                                                SyntaxElement written_operand,
                                                bool postfix)
{
    auto operand = place_operand(written_operand);
    if (!operand)
        return operand.failure();
    uint8_t how = 0;
    if (!op.is(PreprocessingOpOrPunc::PlusPlus))
        how |= 1;
    if (postfix)
        how |= 2;
    if (auto dependent =
            dependent_operation(op, DependentForm::Increment, how, *operand))
        return *dependent;
    return increment_values(context.location(op), how, *operand);
}

/* [ext:vroom_iterator_increment]: a pointer that a function of vroom's library
   returns.  Its iterators are pointers, for which ++v.begin() is ill-formed,
   and programs write that: iterators of other libraries are classes */
static bool is_iterator_of_ours(const Context &context, Expression e)
{
    if ((e.kind() != ExpressionKind::Call &&
         e.kind() != ExpressionKind::MemberCall) ||
        e.is_lvalue() || !e.type().as_pointer())
        return false;
    Scope region = e.called().scope();
    while (auto owner = region.owner()) {
        if (auto in = owner->as_namespace()) {
            size_t n = 0;
            const char *name = context.spelling(in->name(), &n);
            return in->is_inline() && std::string_view(name, n) == "__v1" &&
                   declared_in_std(*in);
        }
        region = owner->scope();
    }
    return false;
}

/* [expr.pre.incr], [expr.post.incr] of an analysed operand (`how`:
   DependentForm::Increment's bits) */
Analysed<Expression> ExpressionRules::increment_values(Location at, uint8_t how,
                                                       Expression operand)
{
    if (operand.kind() == ExpressionKind::Property)
        return property_increment(at, how, operand);
    bool adds = (how & 1) == 0;
    bool postfix = (how & 2) != 0;
    Type type = operand.type();
    /* [over.inc]/1: "When the postfix increment is called as a result of
       using the ++ operator, the int argument will have value zero." */
    if (overloadable(operand)) {
        PreprocessingOpOrPunc token = PreprocessingOpOrPunc::MinusMinus;
        if (adds)
            token = PreprocessingOpOrPunc::PlusPlus;
        Optional<Expression> zero;
        if (postfix)
            zero = Expression(new (context) LiteralExpression(
                at, Type::fundamental(FundamentalType::Int), 0,
                LiteralCategory::Integer));
        auto called = overloaded_operator(at, token, operand, zero);
        if (!called)
            return called.failure();
        if (*called)
            return **called;
        if (type.as_class()) {
            if (Checked converted =
                    built_in_converted(at, token, operand, zero);
                !converted)
                return converted.failure();
            type = operand.type();
        }
        /* [expr.pre.incr]/1: no enumeration is incremented by the built-in
           operator (clang's words) */
        const char *what = "decrement";
        if (adds)
            what = "increment";
        if (type.atomic_value().is_enumeration())
            return context.ill_formed(at, "expr.pre.incr",
                                      "cannot {} expression of enum type '{}'",
                                      what, type);
        if (type.as_class())
            return context.ill_formed(at, "expr.pre.incr",
                                      "cannot {} value of type '{}'", what,
                                      type);
    }
    if (type.as_vector()) {
        const char *what = "decrement";
        if (adds)
            what = "increment";
        return context.ill_formed(at, "ext:gnu_vector_size",
                                  "cannot {} value of type '{}'", what, type);
    }
    if (type.atomic_value() == Type::fundamental(FundamentalType::Bool)) {
        if (!adds)
            return context.ill_formed(
                at, "expr.pre.incr",
                "cannot decrement expression of type bool");
        /* ([diff.cpp14.expr]/1) */
        if (!context.has(LanguageFeature::BoolIncrement))
            return context.ill_formed(at, "expr.pre.incr",
                                      "ISO C++17 does not allow incrementing "
                                      "expression of type bool");
    }
    if (!postfix && is_iterator_of_ours(context, operand))
        return built_in_binary(
            at, adds ? BinaryOperator::Add : BinaryOperator::Subtract, operand,
            new (context)
                LiteralExpression(at, Type::fundamental(FundamentalType::Int),
                                  1, LiteralCategory::Integer));
    if (!operand.is_lvalue() || type.is_const() || type.as_array() ||
        type.as_function_type())
        return not_modifiable(at, operand);
    if (type.as_reference())
        return context.not_yet(at, "expr.ass",
                               "an assignment to a reference's type");
    Type target = type.unqualified();
    BinaryOperator binary = BinaryOperator::Subtract;
    if (adds)
        binary = BinaryOperator::Add;
    Expression one = new (context)
        LiteralExpression(at, Type::fundamental(FundamentalType::Int), 1,
                          LiteralCategory::Integer);
    Expression old = new (context) AssignedValue(at, target.loaded_type());
    auto computed = built_in_binary(at, binary, old, one);
    if (!computed)
        return computed.failure();
    auto value = InitializationRules(context).copy_initialize(
        computed_type(target), *computed);
    if (!value)
        return value.failure();
    Optional<Type> named;
    if (target.as_atomic() && !postfix)
        named = target.loaded_type();
    Expression assigned = new (context)
        AssignmentExpression(at, operand, one, stored_value(target, *value),
                             binary, named, !postfix);
    if (!postfix)
        return assigned;
    return new (context) PostIncrementExpression(at, assigned);
}

} // namespace cplusplus::sema

} // extern "C++"

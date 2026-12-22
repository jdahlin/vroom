/*
 * expression.cpp: the evaluation of expressions (evaluator.h).
 */
#include "evaluator.h"
#include "../restore.h"

namespace cplusplus::sema2
{

namespace
{

EvaluationResult value_of(uint64_t value)
{
    return {.value = value};
}

/* no value, and nothing a note says */
EvaluationResult not_constant()
{
    return {.status = EvaluationStatus::NotConstant};
}

EvaluationResult violated(Violation violation, Expression at)
{
    return {.status = EvaluationStatus::NotConstant,
            .violation = violation,
            .at = at};
}

EvaluationResult violated(Violation violation, Expression at, Variable variable)
{
    EvaluationResult result = violated(violation, at);
    result.variable = variable;
    return result;
}

EvaluationResult unsupported(Expression at, const char *subclause,
                             const char *what)
{
    return {.status = EvaluationStatus::Unsupported,
            .unsupported_at = at.where(),
            .subclause = subclause,
            .what = what};
}

bool has_value(const EvaluationResult &result)
{
    return result.status == EvaluationStatus::Value;
}

/* an operation's value, or its fault at `at` */
EvaluationResult operated(Expression at, const OperationValue &value,
                          uint64_t operand, const char *too_wide)
{
    if (value.fault == OperationFault::None)
        return value_of(value.value);
    if (value.fault == OperationFault::NotModelled)
        return unsupported(at, "expr.const", too_wide);
    EvaluationResult result = violated(Violation::Operation, at);
    result.operation = value;
    result.operand = operand;
    return result;
}

} // namespace

EvaluationResult Evaluator::evaluate(Expression prvalue)
{
    ++visit_count;
    if (!folding() || in_initializer || depth)
        return evaluate_node(prvalue);
    if (prvalue.lowering_nonconstant())
        return not_constant();
    EvaluationResult result = evaluate_node(prvalue);
    if (!has_value(result))
        context.mark_lowering_nonconstant(prvalue);
    return result;
}

/* [expr.eq]/4: the same member compares equal, two members of the same
   union too ("If both refer to (possibly different) members of the same
   union"), two others unequal */
EvaluationResult Evaluator::member_pointers_equal(Expression comparison,
                                                  uint64_t left, uint64_t right)
{
    bool equal = left == right;
    if (left != 0 && right != 0) {
        Declaration a = context.member_of_value(left);
        Declaration b = context.member_of_value(right);
        auto f = a.as_function();
        auto g = b.as_function();
        /* "If either is a pointer to a virtual member function, the
           result is unspecified." */
        if ((f && f->is_virtual()) || (g && g->is_virtual()))
            return violated(Violation::None, comparison);
        auto c = a.scope().owner()->as_class();
        if (!f && !g && a.scope() == b.scope() && c &&
            c->key() == ClassKey::Union)
            equal = true;
    }
    if (comparison.binary_operator() == BinaryOperator::NotEqual)
        equal = !equal;
    return value_of(static_cast<uint64_t>(equal));
}

/* [conv.lval]: the value of the object a glvalue designates */
EvaluationResult Evaluator::read(Expression prvalue)
{
    Expression glvalue = prvalue.operand();
    if (!folding()) {
        /* an object a pointer, a call's reference or an operation
           designates (at the top, an assignment is a modification:
           /5.16) */
        if (glvalue.is_call() ||
            glvalue.kind() == ExpressionKind::Indirection ||
            glvalue.kind() == ExpressionKind::Member ||
            glvalue.kind() == ExpressionKind::MemberPointerAccess ||
            (depth && (glvalue.kind() == ExpressionKind::Assignment ||
                       glvalue.kind() == ExpressionKind::Comma ||
                       glvalue.kind() == ExpressionKind::Conditional)))
            return read_designated(glvalue);
        if (glvalue.kind() == ExpressionKind::Assignment)
            return evaluate(glvalue);
    }
    if (glvalue.kind() != ExpressionKind::Name)
        return unsupported(prvalue, "expr.const", "a read of this glvalue");
    auto variable = glvalue.named().as_variable();
    if (!variable)
        return not_constant();
    if (auto object = local(glvalue, *variable)) {
        if (!object->slot)
            return object->failure;
        return load(glvalue, *object->slot);
    }
    if (!variable->is_potentially_constant())
        return violated(Violation::NonConstantVariable, glvalue, *variable);
    /* (none in its own initializer, `constexpr int b = b;`, nor before
       its definition: /5.8 asks an object "initialized with a constant
       expression", /4 its initializing declaration reachable; a const one
       initialized by a call is not constant-initialized, /2) */
    auto initializer = variable->initializer();
    if (!initializer) {
        /* [basic.life]/1: a defined variable whose initializer is not yet
           known is read inside it, before its lifetime begins;
           [expr.const]/5.8 asks one "whose lifetime began within the
           evaluation" or that is usable in constant expressions */
        if (variable->is_defined())
            return violated(Violation::OutsideLifetime, glvalue, *variable);
        return violated(Violation::UnknownInitializer, glvalue, *variable);
    }
    if (variable->constant_state() == ConstantState::Constant)
        return value_of(variable->constant_value());
    if (variable->constant_state() != ConstantState::Unknown)
        return violated(Violation::InitializerNotConstant, glvalue, *variable);
    context.begin_constant(*variable);
    EvaluationResult result;
    bool publish = !folding() || variable->is_constexpr();
    {
        Restore<bool> evaluating(in_initializer, true);
        /* (a constexpr variable has no object to read: its initializer is
           a constant expression, which lowering's fold evaluates as one) */
        Restore<EvaluationPurpose> as(purpose);
        if (variable->is_constexpr())
            purpose = EvaluationPurpose::Language;
        /* (the initializer is not of the active call) */
        Restore<uint32_t> outside(frame_base);
        if (bindings)
            frame_base = bindings->size();
        result = evaluate(*initializer);
    }
    /* a value is final, and so is "not constant"; an unsupported one, and
       lowering's fold, leave the question open */
    Optional<Optional<uint64_t>> found;
    bool limited = result.violation == Violation::DepthExceeded ||
                   result.violation == Violation::StepsExceeded;
    if (publish && has_value(result))
        found = Optional<uint64_t>(result.value);
    else if (publish && !limited &&
             result.status == EvaluationStatus::NotConstant)
        found = Optional<uint64_t>();
    context.end_constant(*variable, found);
    if (has_value(result))
        return result;
    /* the note is of this expression's operations, not of the variable's
       initializer */
    result.violation = Violation::InitializerNotConstant;
    result.at = glvalue;
    result.variable = *variable;
    return result;
}

/* [expr.const]/5.7: "an operation that would have undefined behavior":
   [expr.static.cast]/10, of an enumeration whose underlying type is not
   fixed, "the value is unchanged if the original value is within the
   range of the enumeration values ([dcl.enum]), and otherwise, the
   behavior is undefined" (/8: the values of a hypothetical integer type
   of M bits) */
EvaluationResult Evaluator::within_enumeration(Expression conversion,
                                               uint64_t operand,
                                               uint64_t converted)
{
    auto e = conversion.type().as_enumeration();
    if (!e || e->has_fixed_underlying_type())
        return value_of(converted);
    Type from = conversion.operand().type();
    if (from.is_floating_point())
        return value_of(converted);
    bool from_signed = context.is_signed(from.representation());
    unsigned m = e->value_bits();
    /* (M of 65 bits is refused before: the shifts below need M <= 64) */
    VCHECK(m <= 64);
    bool negative = from_signed && static_cast<int64_t>(operand) < 0;
    uint64_t low = 0, high = UINT64_MAX;
    if (e->has_signed_values()) {
        high = (uint64_t{1} << (m - 1)) - 1;
        low = ~high;
    } else if (m < 64) {
        high = (uint64_t{1} << m) - 1;
    }
    bool within = false;
    if (negative)
        within = e->has_signed_values() &&
                 static_cast<int64_t>(operand) >= static_cast<int64_t>(low);
    else
        within = operand <= high;
    if (within)
        return value_of(converted);
    EvaluationResult result = violated(Violation::EnumerationRange, conversion);
    result.operand = operand;
    result.low = low;
    result.high = high;
    return result;
}

/* a null pointer's value is the constant's; a qualification or void
   conversion keeps its operand's */
EvaluationResult Evaluator::conversion(Expression prvalue)
{
    /* /5.15: "a reinterpret_cast" is not a core constant expression */
    if (!folding() && prvalue.written_cast() == WrittenCast::Reinterpret)
        return violated(Violation::ReinterpretCast, prvalue);
    if (prvalue.operand().type().as_member_pointer()) {
        /* (the member it designates is known by its declaration: a
           reinterpret_cast changes the class it is a member of) */
        if (prvalue.written_cast() == WrittenCast::Reinterpret)
            return not_constant();
        EvaluationResult member = evaluate(prvalue.operand());
        if (has_value(member) &&
            prvalue.conversion() == ConversionKind::Boolean)
            member.value = static_cast<uint64_t>(member.value != 0);
        return member;
    }
    switch (prvalue.conversion()) {
    case ConversionKind::ArrayToPointer:
    case ConversionKind::FunctionToPointer:
        return unsupported(prvalue, "expr.const", "an address constant");
    /* [conv.ptr]/3: the base class subobject's address */
    case ConversionKind::DerivedToBase: {
        auto from = prvalue.operand().type().as_pointer();
        auto to = prvalue.type().as_pointer();
        if (bindings && !folding() && from && to) {
            EvaluationResult pointer = evaluate(prvalue.operand());
            if (!has_value(pointer) || !pointer.value)
                return pointer;
            Located object = designated(pointer.value, prvalue);
            if (!object.slot)
                return object.failure;
            auto derived = from->pointee().as_class();
            auto base = to->pointee().as_class();
            if (derived && base)
                if (auto offset = base_slot(*derived, *base))
                    return value_of(designator(*object.slot + *offset));
        }
    }
        return unsupported(prvalue, "expr.const", "an address constant");
    /* (a void expression has no value to be constant) */
    case ConversionKind::ToVoid:
        return not_constant();
    /* [conv.prom], [conv.integral]/3, [conv.bool]/1, [conv.fpprom],
       [conv.double], [conv.fpint]: the value of the destination type */
    case ConversionKind::IntegralPromotion:
    case ConversionKind::Integral:
    case ConversionKind::Boolean:
    case ConversionKind::FloatingPromotion:
    case ConversionKind::FloatingConversion:
    case ConversionKind::FloatingIntegral: {
        EvaluationResult operand = evaluate(prvalue.operand());
        if (!has_value(operand))
            return operand;
        OperationValue value = context.converted_value(
            operand.value, prvalue.operand().type().representation(),
            prvalue.type().representation());
        /* [dcl.enum]/8: values of a negative one and one of 2^63 or more
           need M of 65 bits, which no 64-bit value models ([impl.clang]'s
           range wraps there): refused */
        if (auto e = prvalue.type().as_enumeration();
            !folding() && e && !e->has_fixed_underlying_type() &&
            e->value_bits() > 64)
            return unsupported(prvalue, "dcl.enum",
                               "a cast to an enumeration whose values need "
                               "more than 64 bits");
        if (!folding() && value.fault == OperationFault::None)
            return within_enumeration(prvalue, operand.value, value.value);
        return operated(prvalue, value, operand.value,
                        "a conversion to a type of more than 64 bits");
    }
    case ConversionKind::NullPointer:
    case ConversionKind::PointerToVoid:
    case ConversionKind::Qualification:
    case ConversionKind::Identity:
    case ConversionKind::FunctionPointer:
    /* (of a member pointer: above) */
    case ConversionKind::MemberOfBase:
    case ConversionKind::MemberOfDerived:
        break;
    }
    return evaluate(prvalue.operand());
}

/* [impl.clang]: __builtin_constant_p inside a constexpr function's
   evaluation asks of the operand with the call's bindings; elsewhere the
   analysis has answered */
EvaluationResult Evaluator::probe(Expression prvalue)
{
    if (prvalue.is_value_dependent())
        return unsupported(prvalue, "temp.dep.constexpr",
                           "a value-dependent constant expression");
    Expression operand = prvalue.operand();
    if (folding() || !bindings || operand.type().as_class() ||
        operand.kind() == ExpressionKind::StringLiteral)
        return value_of(prvalue.value());
    /* (the objects there are now may not be written: a probe that reaches
       a write of one answers 0, and has no effect) */
    Restore<uint32_t> isolated(probe_floor, bindings->size());
    EvaluationResult result = evaluate(operand);
    if (result.status == EvaluationStatus::Unsupported)
        return result;
    return value_of(result.status == EvaluationStatus::Value);
}

EvaluationResult Evaluator::evaluate_node(Expression prvalue)
{
    /* (the right operand of the assignment being evaluated, evaluated
       before its object) */
    if (assigning && assigning->operand == prvalue)
        return value_of(assigning->right);
    switch (prvalue.kind()) {
    /* [temp.dep.constexpr]: its value is the instantiation's */
    case ExpressionKind::TemplateParameterValue:
    case ExpressionKind::Dependent:
    case ExpressionKind::UnresolvedName:
    case ExpressionKind::DependentMember:
    case ExpressionKind::DependentScopeName:
    case ExpressionKind::VariableTemplateId:
    case ExpressionKind::Requires:
    case ExpressionKind::Requirement:
        return unsupported(prvalue, "temp.dep.constexpr",
                           "a value-dependent constant expression");
    /* [temp.dep.constexpr]: of a dependent type, the instantiation's */
    case ExpressionKind::TypeTrait:
        if (prvalue.is_value_dependent())
            return unsupported(prvalue, "temp.dep.constexpr",
                               "a value-dependent constant expression");
        /* [meta.const.eval]: true in what is manifestly constant-evaluated
           (folding is not) */
        if (prvalue.trait() == TypeTraitKind::IsConstantEvaluated) {
            if (folding())
                return not_constant();
            return value_of(1);
        }
        return value_of(prvalue.value());
    /* /11: an address of an object of static storage duration is a
       constant (addresses are not modelled yet) */
    case ExpressionKind::StringLiteral:
        return unsupported(prvalue, "expr.const", "an address constant");
    case ExpressionKind::ConstantProbe:
        return probe(prvalue);
    case ExpressionKind::Literal:
        if (prvalue.type().fundamental_type() == FundamentalType::LongDouble)
            return unsupported(prvalue, "lex.fcon",
                               "the value of a long double");
        [[fallthrough]];
    case ExpressionKind::Noexcept:
    case ExpressionKind::Enumerator:
    case ExpressionKind::SizeOf:
        return value_of(prvalue.value());
    case ExpressionKind::LvalueToRvalue:
        return read(prvalue);
    case ExpressionKind::Call:
    case ExpressionKind::MemberCall:
        return call(prvalue);
    /* (addresses are not modelled yet: no pointer's value is known) */
    case ExpressionKind::IndirectCall:
        return unsupported(prvalue, "expr.const",
                           "the constant evaluation of a call through a "
                           "pointer");
    /* /5.1: "this ([expr.prim.this]), except in a constexpr function
       ([dcl.constexpr]) that is being evaluated as part of E" (no member
       function is evaluated yet); a temporary of class type has no value
       of the model's */
    case ExpressionKind::Name:
    case ExpressionKind::Materialize:
    case ExpressionKind::Construct:
    case ExpressionKind::ValueInitialize:
    case ExpressionKind::Aggregate:
    case ExpressionKind::Assignment:
    case ExpressionKind::Assigned:
    case ExpressionKind::PostIncrement:
        break;
    case ExpressionKind::Conversion:
        return conversion(prvalue);
    /* /11: an address of an object of static storage duration or of a
       function is a constant (addresses are not modelled yet) */
    case ExpressionKind::This:
        if (this_value)
            return value_of(*this_value);
        break;
    case ExpressionKind::AddressOf:
        if (!bindings || folding())
            return unsupported(prvalue, "expr.const", "an address constant");
        return address(prvalue.operand());
    /* (a glvalue, never a prvalue) */
    case ExpressionKind::Indirection:
    case ExpressionKind::Member:
    case ExpressionKind::MemberPointerAccess:
        return not_constant();
    /* [expr.unary.op]/3: member-pointer-value.h's form */
    case ExpressionKind::MemberAddress:
        return value_of(MemberPointerValue::of(*prvalue.declaration()));
    case ExpressionKind::Unary: {
        EvaluationResult operand = evaluate(prvalue.operand());
        if (!has_value(operand))
            return operand;
        return operated(prvalue,
                        context.unary_value(prvalue.unary_operator(),
                                            operand.value,
                                            prvalue.type().representation()),
                        0, "an operation on a type of more than 64 bits");
    }
    /* /5.7: "an operation that would have undefined behavior as specified
       in [intro] through [cpp]" is not a core constant expression */
    case ExpressionKind::Binary: {
        /* (an address is not a constant the lowering folds) */
        bool pointers = prvalue.left().type().as_pointer() ||
                        prvalue.right().type().as_pointer();
        if (folding() && pointers)
            return not_constant();
        EvaluationResult left = evaluate(prvalue.left());
        if (!has_value(left))
            return left;
        EvaluationResult right = evaluate(prvalue.right());
        if (!has_value(right))
            return right;
        if (prvalue.left().type().as_member_pointer())
            return member_pointers_equal(prvalue, left.value, right.value);
        /* [expr.eq]: two pointers are equal when they designate the same
           object (other operations wait for arrays) */
        if (pointers) {
            if (prvalue.binary_operator() == BinaryOperator::Equal)
                return value_of(left.value == right.value);
            if (prvalue.binary_operator() == BinaryOperator::NotEqual)
                return value_of(left.value != right.value);
            return unsupported(prvalue, "expr.const",
                               "this operation on pointers");
        }
        return operated(
            prvalue,
            context.binary_value(
                prvalue.binary_operator(), left.value,
                prvalue.left().type().unqualified().representation(),
                right.value,
                prvalue.right().type().unqualified().representation()),
            right.value, "an operation on a type of more than 64 bits");
    }
    /* [expr.log.and]/1: "the second operand is not evaluated if the first
       operand is false"; [expr.log.or]/1: "if the first operand evaluates
       to true" */
    case ExpressionKind::Logical: {
        EvaluationResult left = evaluate(prvalue.left());
        if (!has_value(left))
            return left;
        if ((left.value != 0) != prvalue.is_logical_and())
            return value_of(static_cast<uint64_t>(left.value != 0));
        EvaluationResult right = evaluate(prvalue.right());
        if (!has_value(right))
            return right;
        return value_of(static_cast<uint64_t>(right.value != 0));
    }
    /* [expr.cond]/1: "only one of the second and third expressions is
       evaluated" */
    case ExpressionKind::Conditional: {
        if (!prvalue.is_prvalue() || prvalue.type().is_void())
            return unsupported(prvalue, "expr.const", "a conditional glvalue");
        EvaluationResult condition = evaluate(prvalue.condition());
        if (!has_value(condition))
            return condition;
        if (condition.value)
            return evaluate(prvalue.if_true());
        return evaluate(prvalue.if_false());
    }
    /* [expr.comma]/1: the left operand, then the right's value (of a left
       operand that is not a prvalue, its evaluation is not modelled) */
    case ExpressionKind::Comma: {
        Expression left = prvalue.left();
        if (left.kind() == ExpressionKind::Conversion &&
            left.conversion() == ConversionKind::ToVoid)
            left = left.operand();
        if (!depth && !left.is_prvalue())
            return unsupported(prvalue, "expr.const",
                               "a comma operator of a glvalue operand");
        EvaluationResult first;
        if (depth || left.type().as_class())
            first = discard(left);
        else
            first = evaluate(left);
        if (!has_value(first))
            return first;
        return evaluate(prvalue.right());
    }
    }
    if (depth && prvalue.kind() == ExpressionKind::PostIncrement) {
        Located object = assign(prvalue.operand());
        if (!object.slot)
            return object.failure;
        return value_of(object.before);
    }
    /* [expr.ass]/6: E1's value in E1 op= E2 */
    if (assigning && prvalue.kind() == ExpressionKind::Assigned)
        return load(assigning->object, assigning->slot);
    /* /5.16: "a modification of an object ([expr.ass], [expr.post.incr],
       [expr.pre.incr]) unless it is applied to a non-volatile lvalue of
       literal type that refers to a non-volatile object whose lifetime
       began within the evaluation of E" (no object's lifetime begins in
       the expression evaluated here) */
    if (prvalue.kind() == ExpressionKind::Assignment ||
        prvalue.kind() == ExpressionKind::PostIncrement)
        return violated(Violation::Modification, prvalue);
    return not_constant();
}

} // namespace cplusplus::sema2

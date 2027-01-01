/*
 * expression.cpp: the evaluation of prvalues (evaluator.h).
 */
module;

#include <initializer_list>
#include <stdint.h>
#include "common/fail.h"

module cplusplus;

import :internal;
import :context;

extern "C++" {

namespace cplusplus::sema
{

/* [expr.prop] */
Evaluated Evaluator::prvalue(Expression e)
{
    ++visit_count;
    if (!folding() || in_initializer)
        return node(e);
    if (e.lowering_nonconstant())
        return violated(Violation::None, e);
    Evaluated result = node(e);
    if (!result)
        context.mark_lowering_nonconstant(e);
    return result;
}

/* [conv.lval]: the value of the object a glvalue designates */
Evaluated Evaluator::read(Expression glvalue)
{
    /* [dcl.struct.bind]: the lvalue a structured binding refers to */
    if (auto bound = structured_binding(glvalue))
        return read(*bound);
    if (glvalue.kind() == ExpressionKind::VectorElement &&
        is_bool_vector(*glvalue.left().type().as_vector()))
        return packed_lane(glvalue);
    if (glvalue.kind() == ExpressionKind::Name)
        if (Evaluated local = local_value(glvalue))
            return local;
    Evaluated object = locate(glvalue);
    if (!object)
        return object;
    /* [conv.lval]/3.1: "the result is a null pointer constant", the object
       not read; its glvalue is evaluated */
    if (glvalue.type().fundamental_type() == FundamentalType::StdNullptrT)
        return value(0);
    return load(glvalue, object.address());
}

/* [expr.const]/5.7: "an operation that would have undefined behavior":
   [expr.static.cast]/10, of an enumeration whose underlying type is not
   fixed, "the value is unchanged if the original value is within the
   range of the enumeration values ([dcl.enum]), and otherwise, the
   behavior is undefined" (/8: the values of a hypothetical integer type
   of M bits) */
Evaluated Evaluator::within_enumeration(Expression conversion,
                                        ConstantValue operand,
                                        ConstantValue converted)
{
    auto e = conversion.type().as_enumeration();
    if (!e || e->has_fixed_underlying_type())
        return valued(converted);
    Type from = conversion.operand().type();
    if (from.is_floating_point())
        return valued(converted);
    unsigned m = e->value_bits();
    /* (M of 65 bits is refused before: the shifts below need M <= 64) */
    VCHECK(m <= 64);
    common::Int128 number = context.integer_of(operand, from.representation());
    common::Int128 one = 1;
    common::Int128 low = 0, high = (one << m) - 1;
    if (e->has_signed_values()) {
        high = (one << (m - 1)) - 1;
        low = -high - 1;
    }
    if (number >= low && number <= high)
        return valued(converted);
    (void)violated(Violation::EnumerationRange, conversion);
    failure.value = operand;
    failure.low = static_cast<uint64_t>(low);
    failure.high = static_cast<uint64_t>(high);
    return {};
}

/* [conv]: a null pointer's value is the constant's; a qualification or void
   conversion keeps its operand's */
Evaluated Evaluator::conversion(Expression e)
{
    /* /5.15: "a reinterpret_cast" is not a core constant expression */
    if (!casts_addresses() && e.written_cast() == WrittenCast::Reinterpret)
        return violated(Violation::ReinterpretCast, e);
    /* (the member it designates is known by its declaration: a
       reinterpret_cast changes the class it is a member of) */
    /* (a null pointer constant, which any pointer is made of, aside) */
    if (e.type().changes_width(e.operand().type()) &&
        e.conversion() != ConversionKind::NullPointer &&
        e.conversion() != ConversionKind::ToVoid) {
        if (!prvalue(e.operand()))
            return {};
        return unsupported(e.where(), "ext:microsoft_calling_convention",
                           "a conversion of a __ptr32 pointer");
    }
    if (e.written_cast() == WrittenCast::Reinterpret &&
        e.operand().type().as_member_pointer())
        return violated(Violation::ReinterpretCast, e);
    if (e.type().as_member_pointer() &&
        e.operand().type().as_member_pointer()) {
        Evaluated operand = prvalue(e.operand());
        if (!operand)
            return {};
        return converted_member(e, operand.value);
    }
    if (e.operand().type().as_complex() &&
        (e.conversion() == ConversionKind::ComplexToReal ||
         e.conversion() == ConversionKind::Boolean)) {
        ComplexOperand x;
        if (!operand_parts(e, e.operand(), x))
            return {};
        if (e.conversion() == ConversionKind::ComplexToReal)
            return valued(x.real);
        FundamentalType which = x.type.representation();
        Evaluated real = operated(
            e, context.converted_value(x.real, which, FundamentalType::Bool),
            x.real);
        if (!real || real.value)
            return real;
        return operated(
            e, context.converted_value(*x.imag, which, FundamentalType::Bool),
            *x.imag);
    }
    switch (e.conversion()) {
    /* [ext:gnu_complex]: the real part, or whether a part is not zero
       (a complex result is made by object_value()) */
    case ConversionKind::ComplexPromotion:
    case ConversionKind::ComplexConversion:
    case ConversionKind::RealToComplex:
    case ConversionKind::ComplexToReal:
        break;
    /* [ext:clang_atomic]: the same value */
    case ConversionKind::ToAtomic:
        return prvalue(e.operand());
    /* [conv.array]/1: "a pointer to the first element of the array";
       [conv.func]/1 */
    case ConversionKind::ArrayToPointer: {
        Evaluated array = locate(e.operand());
        /* [impl.clang]: of a flexible array member */
        if (auto of = e.operand().type().as_array();
            array && !folding() && of && !of->has_bound() &&
            e.operand().kind() == ExpressionKind::Member)
            return stated(e, "array-to-pointer decay of array member without "
                             "known bound is not supported");
        if (array && array.address().is_past_end() && !folding())
            return stated(e, "cannot access array element of pointer past the "
                             "end of object");
        return array;
    }
    case ConversionKind::BackingArray:
    case ConversionKind::FunctionToPointer:
        return locate(e.operand());
    /* [conv.ptr]/3: the base class subobject's address, "The null pointer
       value is converted to the null pointer value of the destination
       type" */
    case ConversionKind::DerivedToBase: {
        Evaluated pointer = prvalue(e.operand());
        if (!pointer || !pointer.value)
            return pointer;
        return derived_to_base(e, pointer.address(),
                               e.operand().type().as_pointer()->pointee(),
                               e.type().as_pointer()->pointee());
    }
    /* (of a glvalue alone: a class with a virtual base) */
    case ConversionKind::DerivedToDirectBase:
        break;
    case ConversionKind::ToVoid:
        return discard(e.operand());
    case ConversionKind::NullPointer: {
        Evaluated null = prvalue(e.operand());
        if (!null)
            return null;
        return value(0);
    }
    /* [conv.prom], [conv.integral]/3, [conv.bool]/1, [conv.fpprom],
       [conv.double], [conv.fpint]: the value of the destination type */
    case ConversionKind::IntegralPromotion:
    case ConversionKind::Integral:
    case ConversionKind::Boolean:
    case ConversionKind::FloatingPromotion:
    case ConversionKind::FloatingConversion:
    case ConversionKind::FloatingIntegral: {
        Evaluated operand = prvalue(e.operand());
        if (!operand)
            return operand;
        FundamentalType from = e.operand().type().representation();
        FundamentalType to = e.type().representation();
        /* [conv.bool]/1: "A ... null pointer value ... is converted to
           false" */
        if (e.operand().type().as_pointer() && of_weak(operand.address()))
            return violated(Violation::None, e);
        if (from == FundamentalType::None ||
            from == FundamentalType::StdNullptrT)
            return value(static_cast<uint64_t>(operand.value != 0));
        if (from == to && !e.type().is_enumeration())
            return operand;
        if (is_address_number(operand.constant(), from)) {
            if (context.width(to) == 64 && e.type().is_integral())
                return operand;
            return violated(Violation::None, e);
        }
        /* [dcl.enum]/8: values of a negative one and one of 2^63 or more
           need M of 65 bits, which no 64-bit value models ([impl.clang]'s
           range wraps there): refused */
        if (auto enumeration = e.type().as_enumeration();
            !folding() && enumeration &&
            !enumeration->has_fixed_underlying_type() &&
            enumeration->value_bits() > 64)
            return unsupported(e.where(), "dcl.enum",
                               "a cast to an enumeration whose values need "
                               "more than 64 bits");
        ConstantValue given = held(operand, e.operand().type());
        OperationValue converted = context.converted_value(given, from, to);
        if (!folding() && converted.fault == OperationFault::None)
            return within_enumeration(e, given, converted.value);
        return operated(e, converted, given);
    }
    /* /5.14: "a conversion from type cv void* to a pointer-to-object
       type" */
    case ConversionKind::PointerFromVoid:
        if (!casts_addresses() &&
            (allocating || memory.allocation_count() ||
             (e.operand().kind() == ExpressionKind::Call &&
              e.operand().called().name().is_allocation())))
            return cast_storage(e);
        if (!casts_addresses()) {
            /* ([impl.clang]: an operand that is not known comes first) */
            if (defining && !prvalue(e.operand()))
                return {};
            return violated(Violation::CastFromVoid, e);
        }
        break;
    /* /5.15: by the cast notation too; lowering's fold has the address */
    case ConversionKind::Pointer:
        if (!casts_addresses())
            return violated(Violation::ReinterpretCast, e);
        break;
    /* (an address is no number, but a null pointer's) */
    case ConversionKind::PointerToIntegral:
    case ConversionKind::IntegralToPointer: {
        /* [impl.clang] -fms-compatibility: a pointer that is a number
           (FIELD_OFFSET) is one */
        if (!casts_addresses() && context.microsoft_compatible() &&
            e.conversion() == ConversionKind::PointerToIntegral) {
            Restore<EvaluationPurpose> as(purpose,
                                          EvaluationPurpose::StaticData);
            Evaluated operand = prvalue(e.operand());
            Optional<uint64_t> number;
            if (operand)
                number = number_of(operand.address());
            if (number)
                return value(
                    context.integral_value(*number, e.type().representation()));
        }
        if (!casts_addresses())
            return violated(Violation::ReinterpretCast, e);
        Evaluated operand = prvalue(e.operand());
        if (!operand)
            return operand;
        /* [impl.clang]: static data keeps a pointer that is a number */
        if (folds_addresses)
            return address_as_number(e, operand);
        if (numbers() && e.conversion() == ConversionKind::IntegralToPointer)
            return value(number_address(operand.value));
        if (numbers()) {
            if (auto number = number_of(operand.address()))
                return value(
                    context.integral_value(*number, e.type().representation()));
            return violated(Violation::None, e);
        }
        /* [impl.clang]: what __builtin_constant_p folds keeps an address
           as a number, which the model does not */
        if (operand.value != 0 && reads_floating)
            return address_as_number(e, operand);
        if (operand.value != 0)
            return violated(Violation::None, e);
        return value(0);
    }
    /* [expr.static.cast]/11 */
    case ConversionKind::BaseToDerived: {
        Evaluated pointer = prvalue(e.operand());
        if (!pointer || !pointer.value)
            return pointer;
        return base_to_derived(e, pointer.address(),
                               e.operand().type().as_pointer()->pointee(),
                               e.type().as_pointer()->pointee());
    }
    /* [ext:gnu_vector_size]: a vector's bytes as an integer ([impl.clang]:
       no constant expression; a splat is a vector) */
    case ConversionKind::VectorBits:
    case ConversionKind::VectorSplat:
        return violated(Violation::None, e);
    case ConversionKind::PointerToVoid: {
        Evaluated pointer = prvalue(e.operand());
        if (pointer)
            note_void_pointer(pointer.address(),
                              e.operand().type().as_pointer()->pointee());
        return pointer;
    }
    case ConversionKind::Qualification:
    case ConversionKind::Identity:
    case ConversionKind::FunctionPointer:
    /* (the member it designates is known by its declaration) */
    case ConversionKind::MemberOfBase:
    case ConversionKind::MemberOfDerived:
        break;
    }
    return prvalue(e.operand());
}

/* /5.7: "an operation that would have undefined behavior as specified in
   [intro] through [cpp]" is not a core constant expression */
/* [expr.spaceship]: -1, 0 or 1, or the unordered value, by <, > and ==
   of the operands' values */
Evaluated Evaluator::three_way(Expression e, ConstantValue left,
                               ConstantValue right)
{
    Type type = e.left().type();
    struct Outcome {
        BinaryOperator op;
        int64_t value;
    };
    for (Outcome o : {Outcome{.op = BinaryOperator::Equal, .value = 0},
                      Outcome{.op = BinaryOperator::Less, .value = -1},
                      Outcome{.op = BinaryOperator::Greater, .value = 1}}) {
        Evaluated holds = value(uint64_t{0});
        if (type.representation() == FundamentalType::None ||
            type.fundamental_type() == FundamentalType::StdNullptrT)
            holds = pointer_comparison(e, o.op,
                                       ConstantAddress::from_value(left.low),
                                       ConstantAddress::from_value(right.low));
        else
            holds = operated(
                e,
                context.binary_value(o.op, left, type.representation(), right,
                                     e.right().type().representation()),
                right);
        if (!holds)
            return holds;
        if (holds.value)
            return value(static_cast<uint64_t>(o.value));
    }
    return value(static_cast<uint64_t>(int64_t{e.unordered_value()}));
}

/* [expr.compound] */
Evaluated Evaluator::binary(Expression e)
{
    Expression l = e.left();
    Expression r = e.right();
    Type left_type = l.type();
    Type right_type = r.type();
    if (left_type.as_complex() || right_type.as_complex())
        return complex_compare(e);
    /* [ext:clang_blocks] [impl.clang]: no comparison of block pointers is
       a constant */
    if (left_type.as_block_pointer())
        return unsupported(e.where(), "expr.const",
                           "a comparison of block pointers in a constant "
                           "expression");
    /* [expr.sub]/1: an integer written before the pointer added to it */
    Evaluated right{};
    if (e.right_first()) {
        right = prvalue(r);
        if (!right)
            return right;
    }
    Evaluated left = prvalue(l);
    if (!left) {
        if (!e.right_first() && overlooked())
            (void)prvalue(r);
        return {};
    }
    ConstantValue x = held(left, left_type);
    if (!e.right_first())
        right = prvalue(r);
    if (!right)
        return right;
    ConstantValue y = held(right, right_type);
    if (is_address_number(x, left_type.representation()) ||
        is_address_number(y, right_type.representation())) {
        /* (an address plus a number is one more relocation) */
        if (!probing && !folding() &&
            (e.binary_operator() == BinaryOperator::Add ||
             e.binary_operator() == BinaryOperator::Subtract))
            return unsupported(e.where(), "expr.const",
                               "arithmetic on an address as an integer");
        return violated(Violation::None, e);
    }
    if (e.binary_operator() == BinaryOperator::ThreeWay)
        return three_way(e, x, y);
    if (left_type.as_member_pointer() && right_type.as_member_pointer())
        return member_pointers_equal(e, left.value, right.value);
    if (left_type.representation() == FundamentalType::None ||
        right_type.representation() == FundamentalType::None ||
        left_type.fundamental_type() == FundamentalType::StdNullptrT)
        return pointer_binary(e, left.value, right.value);
    return operated(e,
                    context.binary_value(e.binary_operator(), x,
                                         left_type.representation(), y,
                                         right_type.representation()),
                    y);
}

/* [impl.clang]: __builtin_constant_p inside a constexpr function's
   evaluation asks of the operand with the call's objects; elsewhere the
   analysis has answered */
/* [impl.clang]: an address converted to an integer, or back, in what is
   folded: a number is the pointer of that number; an address's number is
   kept as its value, which no arithmetic is done on */
Evaluated Evaluator::address_as_number(Expression e, Evaluated operand)
{
    if (e.conversion() == ConversionKind::IntegralToPointer) {
        if (is_address_number(operand.constant(),
                              e.operand().type().representation()))
            return operand;
        return value(number_address(operand.value));
    }
    if (auto number = number_of(operand.address()))
        return value(
            context.integral_value(*number, e.type().representation()));
    if (context.width(e.type().representation()) <
        context.pointer_layout().size * 8)
        return violated(Violation::None, e);
    address_numbers.append(operand.value);
    return value(operand.value);
}

bool Evaluator::is_address_number(ConstantValue v, FundamentalType type) const
{
    if (address_numbers.empty() || type == FundamentalType::None)
        return false;
    bool found = false;
    for (uint64_t number : address_numbers)
        found = found || number == v.low;
    return found;
}

bool Evaluator::probed_constant(Type type, ConstantValue probed) const
{
    if (!type.as_pointer() && !is_address_number(probed, type.representation()))
        return true;
    return constant_pointer(ConstantAddress::from_value(probed.low));
}

bool Evaluator::constant_pointer(ConstantAddress at) const
{
    return number_of(at).has_value() ||
           (at.base() == Base::StringLiteral && at.offset() == 0) ||
           at.base() == Base::TypeInfo;
}

Evaluated Evaluator::probe(Expression e)
{
    if (e.is_value_dependent())
        return unsupported(e.where(), "temp.dep.constexpr",
                           "a value-dependent constant expression");
    Expression operand = e.operand();
    if (leaves_questions && !e.value().low && asked_when_inlined(operand))
        return violated(Violation::None, e);
    if (folding() || (!depth && !of_call) || operand.type().as_class() ||
        operand.kind() == ExpressionKind::StringLiteral)
        return valued(e.value());
    /* (the objects there are now may not be written: a probe that reaches
       a write of one answers 0, and has no effect) */
    uint32_t mark = memory.top();
    Restore<uint32_t> isolated(probe_floor, mark);
    /* [impl.clang]: the operand is folded, an address converted to an
       integer kept */
    Restore<bool> folds(reads_floating, true);
    Restore<bool> speculative(probing, true);
    Evaluated probed = prvalue(operand);
    memory.truncate(mark);
    if (!probed && failure.status == EvaluationStatus::Unsupported)
        return probed;
    /* (a pointer is one when it is to a string literal's first element or
       null) */
    bool known = probed.known;
    if (known)
        known = probed_constant(operand.type(), probed.constant());
    /* [impl.clang]: a condition's: the code asks again, but of an operand
       with a side effect, which is no constant there either */
    bool writes = !probed && failure.violation == Violation::Modification;
    if (!known && !writes && dynamic_initializer)
        return violated(Violation::None, e);
    return value(static_cast<uint64_t>(known));
}

/* [expr.context]/2: a discarded-value expression: its effects */
Evaluated Evaluator::discard(Expression e)
{
    if (e.is_prvalue()) {
        if (e.kind() == ExpressionKind::Conversion &&
            e.conversion() == ConversionKind::ToVoid)
            return discard(e.operand());
        if (e.kind() == ExpressionKind::Comma) {
            if (Evaluated left = discard(e.left()); !left && !overlooked())
                return left;
            return discard(e.right());
        }
        if (e.kind() == ExpressionKind::Conditional) {
            Restore<Optional<Common>> restore(common, common);
            if (Evaluated shared = share_common(e); !shared)
                return shared;
            Evaluated condition = prvalue(e.condition());
            if (!condition)
                return condition;
            if (condition.value)
                return discard(e.if_true());
            return discard(e.if_false());
        }
        Type type = e.type();
        if (!type.as_class() && !type.as_array()) {
            return prvalue(e);
        }
        if (folding())
            return violated(Violation::None, e);
        /* [class.temporary]/2: a prvalue of class type is a temporary */
        Evaluated object = make(e.where(), type);
        if (!object)
            return object;
        memory[*memory.find(object.address().number())].temporary = true;
        if (!initialize(object.address(), type, e))
            return {};
        destroyed_later(object.address(), type);
        return object;
    }
    /* (a glvalue is not read, a volatile one aside: that is no constant
       expression) */
    if (e.type().is_volatile())
        return violated(Violation::None, e);
    if (e.kind() == ExpressionKind::Name) {
        auto variable = e.named().as_variable();
        if (!variable || !variable->type().as_reference() ||
            context.has(
                LanguageFeature::UnknownReferencesInConstantExpressions))
            return value(0);
    }
    return locate(e);
}

/* [expr.prop] */
/* a floating type, or a complex or vector one of floating elements */
static bool is_floating_values(Type type)
{
    if (auto complex = type.as_complex())
        type = complex->part();
    else if (auto vector = type.as_vector())
        type = vector->element();
    return type.is_floating_point();
}

/* [cfenv.syn]: whether `e` rounds in a way a pragma says the evaluation
   must not decide: a directed rounding mode is not modelled, and code under a
   mode or exceptions unknown to the compiler computes its own ([impl.clang]:
   a constant expression rounds to nearest) */
bool Evaluator::rounding_kept(Expression e)
{
    ExpressionKind kind = e.kind();
    if (kind != ExpressionKind::Binary && kind != ExpressionKind::Conversion &&
        kind != ExpressionKind::VectorOperation)
        return true;
    /* (a conversion to an integer is toward zero in every mode, and raises
       an exception of what it drops) */
    bool to_integer = kind == ExpressionKind::Conversion &&
                      !is_floating_values(e.type()) &&
                      is_floating_values(e.operand().type());
    if (!is_floating_values(e.type()) && !to_integer)
        return true;
    using Mode = SourceFiles::FloatingRoundingMode;
    Mode mode = context.rounding_at(e.where());
    if (mode == Mode::Default || mode == Mode::Tonearest)
        return true;
    if (mode != Mode::Unknown) {
        if (to_integer)
            return true;
        (void)unsupported(e, "an operation in a directed rounding mode");
        return false;
    }
    if (!folding())
        return true;
    (void)violated(Violation::None, e);
    return false;
}

Evaluated Evaluator::node(Expression e)
{
    /* (an operator chain is analysed by a loop, and is a call deep here for
       each of its operands) */
    if (port::stack_guard_low())
        return unsupported(e.where(), "implimits",
                           "an expression nested deeper than the stack allows");
    /* (the right operand of the assignment being evaluated, evaluated
       before its object) */
    if (common && common->operand == e)
        return common->made;
    if (assigning && assigning->operand == e)
        return valued(assigning->right);
    if (!rounding_kept(e))
        return {};
    if (e.type().as_vector())
        return object_value(e);
    if (e.type().as_complex())
        return object_value(e);
    switch (e.kind()) {
    /* [ext:clang_vla]: a bound's effects; a variably sized type's size is no
       constant expression */
    case ExpressionKind::VariableBound:
        return discard(e.operand());
    case ExpressionKind::VariableSize:
        return violated(Violation::None, e);
    case ExpressionKind::LvalueToRvalue: {
        Type type = e.type();
        if (type.as_class())
            return discard(e);
        return read(e.operand());
    }
    case ExpressionKind::Literal:
        return valued(e.value());
    case ExpressionKind::Noexcept:
    case ExpressionKind::Enumerator:
    /* [temp.dep.constexpr]/2 */
    case ExpressionKind::SizeOf:
    case ExpressionKind::OffsetOf:
        if (e.is_value_dependent())
            return unsupported(e.where(), "temp.dep.constexpr",
                               "a value-dependent constant expression");
        return valued(e.value());
    case ExpressionKind::BitCast: {
        if (e.type().as_class())
            return discard(e);
        Evaluated made = make(e.where(), e.type());
        if (!made || !bit_cast(made.address(), e))
            return {};
        return load_scalar(e, made.address(), e.type(), none_value);
    }
    case ExpressionKind::Constant:
        if (e.type().as_class())
            return discard(e);
        return valued(e.constant());
    case ExpressionKind::Binary:
        return binary(e);
    case ExpressionKind::Conversion:
        return conversion(e);
    case ExpressionKind::Unary: {
        /* [ext:gnu_complex]: a part of a complex prvalue */
        if (auto complex = e.operand().type().as_complex()) {
            Evaluated whole = prvalue(e.operand());
            if (!whole)
                return whole;
            uint32_t i = 0;
            if (e.unary_operator() == UnaryOperator::Imag)
                i = 1;
            Type part = complex->part().unqualified();
            return load_scalar(e, part_at(whole.address(), part, i), part,
                               none_value);
        }
        Evaluated operand = prvalue(e.operand());
        if (!operand)
            return operand;
        /* (a pointer's: [expr.unary.op]/7's + and /9's ! of one converted
           to bool before) */
        if (e.type().as_pointer())
            return operand;
        if (is_address_number(operand.constant(), e.type().representation()))
            return violated(Violation::None, e);
        return operated(e,
                        context.unary_value(e.unary_operator(),
                                            held(operand, e.type()),
                                            e.type().representation()),
                        {});
    }
    case ExpressionKind::Call:
    case ExpressionKind::MemberCall:
    case ExpressionKind::IndirectCall:
        return call(e);
    /* [ext:clang_blocks] [impl.clang]: no constant */
    case ExpressionKind::BlockLiteral:
        return violated(Violation::None, e);
    /* [temp.dep.constexpr]: its value is the instantiation's */
    case ExpressionKind::TemplateParameterValue:
    case ExpressionKind::Lambda:
    case ExpressionKind::Dependent:
    case ExpressionKind::UnresolvedName:
    case ExpressionKind::Property:
    case ExpressionKind::DependentMember:
    case ExpressionKind::DependentScopeName:
    case ExpressionKind::VariableTemplateId:
    case ExpressionKind::OverloadSet:
    case ExpressionKind::Requires:
    case ExpressionKind::Requirement:
        return unsupported(e.where(), "temp.dep.constexpr",
                           "a value-dependent constant expression");
    /* [expr.const]/5: "an await-expression", "a yield-expression", "a
       throw-expression" */
    case ExpressionKind::Await:
    case ExpressionKind::Throw:
        return stated(e, "subexpression not valid in a constant expression");
    /* [expr.const]/5: transient allocations, and a dynamic_cast or typeid
       of an object's dynamic type, are not modelled */
    case ExpressionKind::New:
        return allocate(e);
    case ExpressionKind::Delete:
        return deallocate(e);
    case ExpressionKind::DynamicCast:
        return cast_dynamically(e);
    case ExpressionKind::Destroy:
        return end_lifetime(e);
    case ExpressionKind::TypeId:
    case ExpressionKind::Caught:
        return unsupported(e.where(), "expr.const",
                           "a new-expression or run-time type in a "
                           "constant expression");
    /* [temp.dep.constexpr]: of a dependent type, the instantiation's */
    case ExpressionKind::TypeTrait:
        if (e.is_value_dependent())
            return unsupported(e.where(), "temp.dep.constexpr",
                               "a value-dependent constant expression");
        /* [meta.const.eval]: true in what is manifestly constant-evaluated
           (folding is not) */
        if (e.trait() == TypeTraitKind::IsConstantEvaluated) {
            if (folding())
                return violated(Violation::None, e);
            return value(static_cast<uint64_t>(!dynamic_initializer));
        }
        return valued(e.value());
    case ExpressionKind::ConstantProbe:
        return probe(e);
    /* /5.1: "this ([expr.prim.this]), except in a constexpr function
       ([dcl.constexpr]) that is being evaluated as part of E" */
    case ExpressionKind::This:
        if (frame.object.is_null())
            return stated(e, "use of 'this' pointer is only allowed within "
                             "the evaluation of a call to a 'constexpr' "
                             "member function");
        return value(frame.object);
    case ExpressionKind::AddressOf:
        return locate(e.operand());
    /* (a glvalue, never a prvalue) */
    case ExpressionKind::MemberPointerAccess:
        break;
    /* [expr.unary.op]/3: member-pointer-value.h's form */
    case ExpressionKind::MemberAddress:
        return value(MemberPointerValue::of(*e.declaration()));
    /* [expr.log.and]/1: "the second operand is not evaluated if the first
       operand is false"; [expr.log.or]/1: "if the first operand evaluates
       to true" */
    case ExpressionKind::Logical: {
        Evaluated left = prvalue(e.left());
        if (!left)
            return left;
        if ((left.value != 0) != e.is_logical_and())
            return value(static_cast<uint64_t>(left.value != 0));
        Evaluated right = prvalue(e.right());
        if (!right)
            return right;
        return value(static_cast<uint64_t>(right.value != 0));
    }
    /* [expr.cond]/1: "only one of the second and third expressions is
       evaluated" */
    case ExpressionKind::Conditional: {
        if (e.type().is_void() || e.type().as_class())
            return discard(e);
        Restore<Optional<Common>> restore(common, common);
        if (Evaluated shared = share_common(e); !shared)
            return shared;
        Evaluated condition = prvalue(e.condition());
        if (!condition)
            return either_arm(e);
        /* [impl.clang]: `__builtin_constant_p(e) ? e : other` folds e as
           the probe did */
        Expression chooses = e.condition().without_conversions();
        Restore<bool> reads(
            reads_floating,
            reads_floating || chooses.kind() == ExpressionKind::ConstantProbe);
        if (condition.value)
            return prvalue(e.if_true());
        return prvalue(e.if_false());
    }
    /* [expr.comma]/1: the left operand, then the right's value */
    case ExpressionKind::Comma: {
        if (Evaluated left = discard(e.left()); !left && !overlooked())
            return left;
        if (e.type().is_void() || e.type().as_class())
            return discard(e.right());
        return prvalue(e.right());
    }
    case ExpressionKind::PostIncrement: {
        ConstantValue before;
        if (Evaluated object = assign(e.operand(), before); !object)
            return object;
        return valued(before);
    }
    /* [expr.ass]/6: E1's value in E1 op= E2 (a trait's declval operand is
       never evaluated) */
    case ExpressionKind::Assigned:
        if (assigning)
            return valued(assigning->before);
        break;
    /* (an object: discard() and initialize() make it) */
    case ExpressionKind::Construct:
    case ExpressionKind::ValueInitialize:
    case ExpressionKind::Aggregate:
        return discard(e);
    case ExpressionKind::StatementExpression:
        if (e.type().as_class())
            return discard(e);
        return statement_expression(e);
    case ExpressionKind::LabelAddress:
        return value(ConstantAddress::of_label(e.label().index()));
    /* (a list is converted before it is evaluated; glvalues: locate()) */
    case ExpressionKind::BracedList:
    case ExpressionKind::Designated:
    case ExpressionKind::StringLiteral:
    case ExpressionKind::Name:
    case ExpressionKind::Materialize:
    case ExpressionKind::Assignment:
    case ExpressionKind::Indirection:
    case ExpressionKind::Member:
    case ExpressionKind::VectorElement:
        break;
    case ExpressionKind::VectorOperation:
        return vector_scalar(e);
    case ExpressionKind::Elementwise:
        return elementwise(e);
    case ExpressionKind::ArrayElement:
    case ExpressionKind::Forwarded:
        break;
    }
    return violated(Violation::None, e);
}

/* [class.copy.assign]/12: each element in turn, its temporaries ended
   with it */
Evaluated Evaluator::elementwise(Expression e)
{
    ArrayType array = *e.left().type().as_array();
    for (uint64_t i = 0; i < array.bound(); i++) {
        if (++steps > step_limit)
            return out_of_steps();
        element_indexes.append(static_cast<uint32_t>(i));
        uint32_t mark = memory.top();
        bool made = static_cast<bool>(discard(e.right())) &&
                    end_full_expression(mark, e);
        element_indexes.resize(element_indexes.size() - 1);
        if (!made)
            return {};
    }
    return value(0);
}

} // namespace cplusplus::sema

} // extern "C++"

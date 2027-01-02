/*
 * atomic-values.cpp: [ext:clang_atomic] the objects of _Atomic types
 * (doc/PLAN-sema-migration.md "Atomics"): their reads and writes,
 * sequentially consistent, and the one read-modify-write of their compound
 * assignments, increments and decrements.  An atomic value is its T's, held
 * in a slot of the atomic type's size where its bytes are compared and
 * exchanged: by an instruction of 1, 2, 4 and 8 bytes, by libatomic of
 * another size.
 */
module;

#include <optional>
#include <stdint.h>

module cplusplus;

import :internal;
import :lower;

extern "C++" {

namespace cplusplus::sema
{

using codegen::gen::AtomicAccess;
using codegen::gen::AtomicCode;
using codegen::gen::AtomicOperation;
using codegen::gen::AtomicValue;
using codegen::gen::Binary;
using codegen::gen::FunctionBuilder;
using codegen::gen::is_int128;
using codegen::gen::Scalar;
using codegen::gen::Value;

AtomicCode Lowering::atomics(FunctionBuilder &b)
{
    return {b, passing_rules(),
            codegen::gen::AtomicTarget{
                .target = back_end.target(),
                .is_optimized = !back_end.is_unoptimized(),
                .has_wasm_atomics = back_end.has_wasm_atomics()}};
}

AtomicAccess Lowering::atomic_access(Type atomic, Value address,
                                     Optional<uint32_t> known) const
{
    ObjectLayout layout = *context.layout(atomic);
    return codegen::gen::atomic_access(address, layout.size,
                                       known.value_or(layout.alignment),
                                       atomic.is_volatile());
}

AtomicValue Lowering::atomic_type(Type value) const
{
    ObjectLayout layout = *context.layout(value);
    AtomicValue made{.wide = wide_kind(value),
                     .size = layout.size,
                     .align = layout.alignment};
    if (Optional<Scalar> scalar = scalar_of(value))
        made.scalar = *scalar;
    return made;
}

/* the library's operation that `op` is; none: it has no such */
static Optional<AtomicOperation::Kind> atomic_operation(BinaryOperator op)
{
    switch (op) {
    case BinaryOperator::Add:
        return AtomicOperation::Kind::Add;
    case BinaryOperator::Subtract:
        return AtomicOperation::Kind::Sub;
    case BinaryOperator::BitAnd:
        return AtomicOperation::Kind::And;
    case BinaryOperator::BitOr:
        return AtomicOperation::Kind::Or;
    case BinaryOperator::BitXor:
        return AtomicOperation::Kind::Xor;
    default:
        return none_value;
    }
}

Value Lowering::atomic_read(Type atomic, Value address, Scalar scalar,
                            FunctionBuilder &b)
{
    AtomicAccess object = atomic_access(atomic, address);
    Value slot = b.slot(object.size, object.align);
    atomics(b).load(object, slot);
    return b.load({.address = slot, .scalar = scalar, .align = object.align});
}

/* the read of an atomic object that a glvalue of the value's type also
   names: ++a's, which is an lvalue of T, and a = b's, whose value is what
   was stored, not read retry */
Value Lowering::read_atomic(Expression glvalue, Scalar scalar,
                            FunctionBuilder &b)
{
    if (glvalue.kind() == ExpressionKind::Assignment) {
        Value stored;
        (void)atomic_assign(glvalue, stored, b);
        return stored;
    }
    Value at = accessed_address(glvalue, b);
    return atomic_read(glvalue.type(), at, scalar, b);
}

/* x += y, x -= y of an integer or x++ of a pointer: one instruction adds
   it, where the delta is what T's conversion of the sum leaves */
Optional<Value> Lowering::atomic_delta(Expression e, Value right,
                                       const AtomicAccess &object,
                                       FunctionBuilder &b)
{
    auto op = e.compound_operator();
    if (*op != BinaryOperator::Add && *op != BinaryOperator::Subtract)
        return none_value;
    Type value = e.assigned_object().type().atomic_value();
    Type operand = e.assigned_operand().type();
    if (!object.lock_free || !operand.is_integral())
        return none_value;
    Optional<Scalar> given = scalar_of(operand);
    if (!given)
        return none_value;
    Value delta;
    if (auto pointer = value.as_pointer()) {
        auto element = context.layout(pointer->pointee());
        if (!element)
            return none_value;
        delta = b.binary(
            Binary::Mul, b.convert(right, *given, Scalar::I64),
            b.integer(vir::Type::I64, static_cast<int64_t>(element->size)),
            false, false);
    } else if (value.is_integral() &&
               value.fundamental_type() != FundamentalType::Bool) {
        delta = b.convert(
            right, *given,
            codegen::gen::atomic_bits(static_cast<uint32_t>(object.size)));
    } else {
        return none_value;
    }
    if (*op == BinaryOperator::Subtract)
        delta = b.negate(delta);
    return delta;
}

/* x += y, x++ and the like of an __int128, y an integer: libatomic's own
   operation, the value before in the slot returned */
Optional<Value> Lowering::atomic_wide_delta(Expression e, Value right,
                                            const AtomicAccess &object,
                                            FunctionBuilder &b)
{
    Type value = e.assigned_object().type().atomic_value();
    Type operand = e.assigned_operand().type();
    Optional<AtomicOperation::Kind> operation =
        atomic_operation(*e.compound_operator());
    if (!operation || !is_int128(wide_kind(value)) || object.align < 16 ||
        !(operand.is_integral() || operand.is_unscoped_enumeration()))
        return none_value;
    Value delta = right;
    if (!is_wide(operand)) {
        delta = b.slot(16, 16);
        wide(b).from_scalar(right, *scalar_of(operand), delta,
                            wide_kind(value));
    }
    Value old = b.slot(16, 16);
    (void)atomics(b).fetch_sixteen(*operation, object, delta, old);
    return old;
}

/* [ext:clang_atomic]: E1 = E2 and E1 op= E2 of an atomic E1; the object's
   address, and in `stored` the value stored (a scalar's) or its bytes'
   address */
Value Lowering::atomic_assign(Expression e, Value &stored, FunctionBuilder &b)
{
    Expression object = e.assigned_object();
    Type value_type = object.type().atomic_value();
    Optional<Scalar> scalar = scalar_of(value_type);
    bool compound = static_cast<bool>(e.compound_operator());
    Value right;
    if (scalar || compound)
        right = expression(e.assigned_operand(), b);
    Value left = accessed_address(object, b);
    AtomicAccess access = atomic_access(object.type(), left);
    last_old_left = none_value;
    if (!compound) {
        Value desired = atomics(b).slot(access);
        if (scalar) {
            Restore<Optional<AssignmentState>> active(
                assignment, AssignmentState{.operand = e.assigned_operand(),
                                            .right = right});
            stored = expression(e.assigned_value(), b);
            b.store(
                {.address = desired, .scalar = *scalar, .align = access.align},
                stored);
        } else {
            initialize_object(e.assigned_value(), desired, false, b);
            stored = desired;
        }
        atomics(b).store(access, desired);
        return left;
    }
    if (Optional<Value> delta = atomic_delta(e, right, access, b)) {
        Scalar held =
            codegen::gen::atomic_bits(static_cast<uint32_t>(access.size));
        Value old = atomics(b).add(access, *delta);
        if (value_type.as_pointer())
            old = atomics(b).to_pointer(old);
        else
            old = b.convert(old, held, *scalar);
        Value kept = b.slot(access.size, access.align);
        b.store({.address = kept, .scalar = *scalar, .align = access.align},
                old);
        last_old_left = old;
        Restore<Optional<AssignmentState>> active(
            assignment, AssignmentState{.operand = e.assigned_operand(),
                                        .right = right,
                                        .old_left = old});
        stored = expression(e.assigned_value(), b);
        return left;
    }
    if (Optional<Value> old = atomic_wide_delta(e, right, access, b)) {
        stored = b.slot(access.size, access.align);
        last_old_left = *old;
        Restore<Optional<AssignmentState>> active(
            assignment, AssignmentState{.operand = e.assigned_operand(),
                                        .right = right,
                                        .old_left = *old});
        initialize_object(e.assigned_value(), stored, false, b);
        return left;
    }
    Value expected = b.slot(access.size, access.align);
    atomics(b).load(access, expected);
    codegen::gen::Label retry = b.label();
    codegen::gen::Label exchanged = b.label();
    b.branch(retry);
    b.place(retry);
    Value old = expected;
    if (scalar)
        old = b.load(
            {.address = expected, .scalar = *scalar, .align = access.align});
    Value desired = atomics(b).slot(access);
    {
        Restore<Optional<AssignmentState>> active(
            assignment, AssignmentState{.operand = e.assigned_operand(),
                                        .right = right,
                                        .old_left = old});
        if (scalar) {
            stored = expression(e.assigned_value(), b);
            b.store(
                {.address = desired, .scalar = *scalar, .align = access.align},
                stored);
        } else {
            initialize_object(e.assigned_value(), desired, false, b);
            stored = desired;
        }
    }
    b.branch_if(atomics(b).compare_exchange(access, expected, desired),
                exchanged, retry);
    b.place(exchanged);
    last_old_left = old;
    return left;
}

} // namespace cplusplus::sema

} // extern "C++"

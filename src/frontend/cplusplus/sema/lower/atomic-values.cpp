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

#include <array>
#include <bit>
#include <optional>
#include <stdint.h>

module cplusplus;

import :internal;
import :lower;

extern "C++" {

namespace cplusplus::sema
{

using codegen::gen::Binary;
using codegen::gen::Compare;
using codegen::gen::FunctionBuilder;
using codegen::gen::is_int128;
using codegen::gen::Place;
using codegen::gen::Scalar;
using codegen::gen::Value;
using codegen::gen::WideKind;
using codegen::gen::WideOperand;

/* __ATOMIC_SEQ_CST, libatomic's memory order */
static constexpr int64_t seq_cst = 5;

Scalar atomic_bits(uint32_t size)
{
    switch (size) {
    case 1:
        return Scalar::U8;
    case 2:
        return Scalar::U16;
    case 4:
        return Scalar::U32;
    default:
        return Scalar::U64;
    }
}

Lowering::AtomicAccess Lowering::atomic_access(Type atomic, Value address,
                                               Optional<uint32_t> known) const
{
    ObjectLayout layout = *context.layout(atomic);
    uint32_t align = known.value_or(layout.alignment);
    return {.address = address,
            .size = layout.size,
            .align = align,
            .lock_free = std::has_single_bit(layout.size) && layout.size <= 8 &&
                         align >= layout.size,
            .is_volatile = atomic.is_volatile()};
}

static Place bits_at(const Lowering::AtomicAccess &object, Value address)
{
    auto size = static_cast<uint32_t>(object.size);
    return {.address = address,
            .scalar = atomic_bits(size),
            .align = size,
            .is_volatile = object.is_volatile};
}

/* [impl.clang]: an object of 16 bytes aligned to them, which libatomic's
   functions of that size take, their values as __int128 */
static bool is_sixteen(const Lowering::AtomicAccess &object)
{
    return object.sized && object.size == 16 && object.align >= 16;
}

/* libatomic's operation of a 16-byte integer that is `op`'s; empty: none */
static const char *sixteen_operation(BinaryOperator op)
{
    switch (op) {
    case BinaryOperator::Add:
        return "__atomic_fetch_add_16";
    case BinaryOperator::Subtract:
        return "__atomic_fetch_sub_16";
    case BinaryOperator::BitAnd:
        return "__atomic_fetch_and_16";
    case BinaryOperator::BitOr:
        return "__atomic_fetch_or_16";
    case BinaryOperator::BitXor:
        return "__atomic_fetch_xor_16";
    default:
        return "";
    }
}

/* a call of one of them; an operand of the object's bytes is at an address,
   a result of 16 bytes stored at `out` */
Value Lowering::atomic_sixteen(const char *name,
                               CheckedSpan<const WideOperand> given,
                               std::optional<Value> out,
                               std::optional<Scalar> result, FunctionBuilder &b)
{
    codegen::gen::Signature shape;
    if (back_end.microsoft_convention())
        shape.microsoft();
    std::optional<WideKind> whole;
    if (out) {
        whole = WideKind::Unsigned128;
        shape.result(wide(b).passing(*whole, true));
    } else if (result) {
        shape.result(*result);
    }
    Value callee = b.symbol_address(runtime_function(name).reference());
    return wide(b).helper_call(callee, given, shape, result, whole, out);
}

WideOperand Lowering::sixteen_bytes(Value at)
{
    return {.kind = WideKind::Unsigned128, .value = at};
}

/* (every access is sequentially consistent) */
WideOperand Lowering::memory_order(FunctionBuilder &b)
{
    return {.value = b.integer(vir::Type::I32, seq_cst), .scalar = Scalar::I32};
}

/* a slot of the object's size, zero: the bytes of the padding compare
   equal */
Value Lowering::atomic_slot(const AtomicAccess &object, FunctionBuilder &b)
{
    Value slot = b.slot(object.size, object.align);
    b.fill(slot, object.align, 0, object.size);
    return slot;
}

void Lowering::atomic_load_into(const AtomicAccess &object, Value to,
                                FunctionBuilder &b)
{
    if (object.lock_free) {
        Place raw = bits_at(object, to);
        raw.is_volatile = false;
        Place at = bits_at(object, object.address);
        at.order = object.order;
        b.store(raw, b.atomic_load(at));
        return;
    }
    if (is_sixteen(object)) {
        std::array given = {
            WideOperand{.value = object.address, .scalar = Scalar::Ptr},
            memory_order(b)};
        (void)atomic_sixteen("__atomic_load_16", {given.data(), given.size()},
                             to, std::nullopt, b);
        return;
    }
    std::array given = {
        b.integer(vir::Type::I64, static_cast<int64_t>(object.size)),
        object.address, to, b.integer(vir::Type::I32, seq_cst)};
    (void)runtime_call("__atomic_load", {given.data(), given.size()},
                       none_value, false, b);
}

void Lowering::atomic_store_from(const AtomicAccess &object, Value from,
                                 FunctionBuilder &b)
{
    if (object.lock_free) {
        Place raw = bits_at(object, from);
        raw.is_volatile = false;
        Place at = bits_at(object, object.address);
        at.order = object.order;
        b.atomic_store(at, b.load(raw));
        return;
    }
    if (is_sixteen(object)) {
        std::array given = {
            WideOperand{.value = object.address, .scalar = Scalar::Ptr},
            sixteen_bytes(from), memory_order(b)};
        (void)atomic_sixteen("__atomic_store_16", {given.data(), given.size()},
                             std::nullopt, std::nullopt, b);
        return;
    }
    std::array given = {
        b.integer(vir::Type::I64, static_cast<int64_t>(object.size)),
        object.address, from, b.integer(vir::Type::I32, seq_cst)};
    (void)runtime_call("__atomic_store", {given.data(), given.size()},
                       none_value, false, b);
}

/* (`expected` may be written though the exchange succeeds: a slot of the
   caller's own, or atomic_exchange_expected()) */
Value Lowering::atomic_compare_exchange_from(const AtomicAccess &object,
                                             Value expected, Value desired,
                                             FunctionBuilder &b)
{
    if (object.lock_free) {
        Place seen = bits_at(object, expected);
        Place made = bits_at(object, desired);
        seen.is_volatile = false;
        made.is_volatile = false;
        Value wanted = b.load(seen);
        Value old = b.atomic_compare_exchange(bits_at(object, object.address),
                                              wanted, b.load(made));
        b.store(seen, old);
        return b.compare(Compare::Eq, old, wanted, false);
    }
    if (is_sixteen(object)) {
        std::array given = {
            WideOperand{.value = object.address, .scalar = Scalar::Ptr},
            WideOperand{.value = expected, .scalar = Scalar::Ptr},
            sixteen_bytes(desired), memory_order(b), memory_order(b)};
        return atomic_sixteen("__atomic_compare_exchange_16",
                              {given.data(), given.size()}, std::nullopt,
                              Scalar::Bool, b);
    }
    std::array given = {
        b.integer(vir::Type::I64, static_cast<int64_t>(object.size)),
        object.address,
        expected,
        desired,
        b.integer(vir::Type::I32, seq_cst),
        b.integer(vir::Type::I32, seq_cst)};
    return runtime_call("__atomic_compare_exchange",
                        {given.data(), given.size()}, Scalar::Bool, false, b);
}

Value Lowering::atomic_read(Type atomic, Value address, Scalar scalar,
                            FunctionBuilder &b)
{
    AtomicAccess object = atomic_access(atomic, address);
    Value slot = b.slot(object.size, object.align);
    atomic_load_into(object, slot, b);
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
        delta = b.convert(right, *given,
                          atomic_bits(static_cast<uint32_t>(object.size)));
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
    const char *function = sixteen_operation(*e.compound_operator());
    if (!*function || !is_int128(wide_kind(value)) || object.align < 16 ||
        !(operand.is_integral() || operand.is_unscoped_enumeration()))
        return none_value;
    Value delta = right;
    if (!is_wide(operand)) {
        delta = b.slot(16, 16);
        wide(b).from_scalar(right, *scalar_of(operand), delta,
                            wide_kind(value));
    }
    Value old = b.slot(16, 16);
    std::array given = {
        WideOperand{.value = object.address, .scalar = Scalar::Ptr},
        sixteen_bytes(delta), memory_order(b)};
    (void)atomic_sixteen(function, {given.data(), given.size()}, old,
                         std::nullopt, b);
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
        Value desired = atomic_slot(access, b);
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
        atomic_store_from(access, desired, b);
        return left;
    }
    if (Optional<Value> delta = atomic_delta(e, right, access, b)) {
        Scalar held = atomic_bits(static_cast<uint32_t>(access.size));
        Value old = b.atomic_add(bits_at(access, left), *delta);
        if (value_type.as_pointer())
            old = b.offset(b.integer(vir::Type::Ptr, 0),
                           from_word(old, false, b));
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
    atomic_load_into(access, expected, b);
    codegen::gen::Label retry = b.label();
    codegen::gen::Label exchanged = b.label();
    b.branch(retry);
    b.place(retry);
    Value old = expected;
    if (scalar)
        old = b.load(
            {.address = expected, .scalar = *scalar, .align = access.align});
    Value desired = atomic_slot(access, b);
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
    b.branch_if(atomic_compare_exchange_from(access, expected, desired, b),
                exchanged, retry);
    b.place(exchanged);
    last_old_left = old;
    return left;
}

} // namespace cplusplus::sema

} // extern "C++"

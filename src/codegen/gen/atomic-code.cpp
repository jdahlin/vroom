/*
 * atomic-code.cpp: atomic objects read, written, exchanged and computed with (include/codegen/atomic-code.h), for
 * every front end.
 */
#include <array>
#include <bit>
#include <optional>
#include <stdint.h>

#include "arch/wasm/vector-operators.h"
#include "codegen/atomic-code.h"

import vir;

namespace codegen::gen
{

using Kind = AtomicOperation::Kind;

/* the values of the __ATOMIC_ macros */
static constexpr int64_t relaxed_order = 0, consume_order = 1,
                         acquire_order = 2, sequential_order = 5;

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

AtomicAccess atomic_access(Value address, uint64_t size, uint32_t align,
                           bool is_volatile)
{
    return {.address = address,
            .size = size,
            .align = align,
            .lock_free =
                std::has_single_bit(size) && size <= 8 && align >= size,
            .is_volatile = is_volatile};
}

/* the object's bytes as an integer, at `address`: a slot */
static Place slot_bits(const AtomicAccess &object, Value address)
{
    const auto size = static_cast<uint32_t>(object.size);
    return {.address = address, .scalar = atomic_bits(size), .align = size};
}

/* ... of the object itself */
static Place object_bits(const AtomicAccess &object)
{
    Place bits = slot_bits(object, object.address);
    bits.is_volatile = object.is_volatile;
    bits.order = object.order;
    return bits;
}

/* [impl.clang]: an object of 16 bytes aligned to them, which libatomic's functions of that size take, their values as
   __int128 */
static bool is_sixteen(const AtomicAccess &object)
{
    return object.sized && object.size == 16 && object.align >= 16;
}

static WideOperand sixteen_bytes(Value at)
{
    return {.kind = WideKind::Unsigned128, .value = at};
}

static WideOperand pointer_operand(Value at)
{
    return {.value = at, .scalar = Scalar::Ptr};
}

/* ---------------- libatomic ---------------- */

/* the order that a call of it passes */
Value AtomicCode::order_of(const std::optional<AtomicOrder> &asked)
{
    if (!asked)
        return b.integer(vir::Type::I32, sequential_order);
    /* (consume is acquire, as in every compiler) */
    if (asked->known)
        return b.integer(vir::Type::I32, *asked->known == consume_order
                                             ? acquire_order
                                             : *asked->known);
    return asked->value;
}

/* a function of 16-byte objects; an operand of the object's bytes is at an address, a result of 16 bytes stored at
   `out` */
Value AtomicCode::call_sixteen(Runtime function, WideOperands given,
                               std::optional<Value> out,
                               std::optional<Scalar> result)
{
    if (out) {
        wide().call_into(function, given, *out, WideKind::Unsigned128);
        return *out;
    }
    Signature shape;
    if (rules.microsoft)
        shape.microsoft();
    if (result)
        shape.result(*result);
    return wide().helper_call(b.symbol_address(runtime_reference(function)),
                              given, shape, result, std::nullopt, std::nullopt);
}

/* ... one of objects of any size */
Value AtomicCode::call(Runtime function, common::VspanRange<const Value> given,
                       std::optional<Scalar> result)
{
    Signature shape;
    if (result)
        shape.result(*result);
    std::array<Value, 6> pieces;
    uint32_t count = 0;
    for (const Value value : given) {
        Scalar scalar = Scalar::I64;
        if (value.type == vir::Type::Ptr)
            scalar = Scalar::Ptr;
        else if (value.type == vir::Type::I32)
            scalar = Scalar::I32;
        shape.parameter(scalar);
        pieces[count++] = b.to_piece(value, scalar);
    }
    return b.call(b.symbol_address(runtime_reference(function)), shape,
                  pieces.data(), count, result.value_or(Scalar::I32),
                  result.has_value());
}

/* (a size_t) */
Value AtomicCode::size_of(const AtomicAccess &object)
{
    vir::Type word = vir::Type::I64;
    if (target.target == vir::Target::Wasm32)
        word = vir::Type::I32;
    return b.integer(word, static_cast<int64_t>(object.size));
}

/* ---------------- objects ---------------- */

Value AtomicCode::slot(const AtomicAccess &object)
{
    const Value made = b.slot(object.size, object.align);
    b.fill(made, object.align, 0, object.size);
    return made;
}

Value AtomicCode::slot_of(const AtomicAccess &object, const AtomicValue &type,
                          Value value)
{
    const Value made = slot(object);
    if (type.scalar)
        b.store(
            {.address = made, .scalar = *type.scalar, .align = object.align},
            value);
    else
        b.copy(made, object.align, value, type.align, type.size);
    return made;
}

Value AtomicCode::value_in(const AtomicValue &type, Value from, uint32_t align,
                           std::optional<Value> into)
{
    if (type.scalar)
        return b.load(
            {.address = from, .scalar = *type.scalar, .align = align});
    Value made;
    if (into)
        made = *into;
    else
        made = b.slot(type.size, type.align);
    b.copy(made, type.align, from, align, type.size);
    return made;
}

Value AtomicCode::to_pointer(Value bits)
{
    if (bits.type == vir::Type::I32)
        bits = b.convert(bits, Scalar::U32, Scalar::I64);
    return b.offset(b.integer(vir::Type::Ptr, 0), bits);
}

/* ---------------- the whole object ---------------- */

void AtomicCode::load(const AtomicAccess &object, Value to)
{
    if (object.lock_free) {
        b.store(slot_bits(object, to), b.atomic_load(object_bits(object)));
        return;
    }
    if (is_sixteen(object)) {
        const std::array given = {pointer_operand(object.address),
                                  order_operand(object.asked)};
        (void)call_sixteen(Runtime::AtomicLoad16,
                           common::vspan(given.data(), given.size()), to,
                           std::nullopt);
        return;
    }
    const std::array given = {size_of(object), object.address, to,
                              order_of(object.asked)};
    (void)call(Runtime::AtomicLoad, common::vspan(given.data(), given.size()),
               std::nullopt);
}

void AtomicCode::store(const AtomicAccess &object, Value from)
{
    if (object.lock_free) {
        b.atomic_store(object_bits(object), b.load(slot_bits(object, from)));
        return;
    }
    if (is_sixteen(object)) {
        const std::array given = {pointer_operand(object.address),
                                  sixteen_bytes(from),
                                  order_operand(object.asked)};
        (void)call_sixteen(Runtime::AtomicStore16,
                           common::vspan(given.data(), given.size()),
                           std::nullopt, std::nullopt);
        return;
    }
    const std::array given = {size_of(object), object.address, from,
                              order_of(object.asked)};
    (void)call(Runtime::AtomicStore, common::vspan(given.data(), given.size()),
               std::nullopt);
}

void AtomicCode::exchange(const AtomicAccess &object, Value from, Value to)
{
    if (object.lock_free) {
        const Value old = b.atomic_exchange(object_bits(object),
                                            b.load(slot_bits(object, from)));
        b.store(slot_bits(object, to), old);
        return;
    }
    if (is_sixteen(object)) {
        const std::array given = {pointer_operand(object.address),
                                  sixteen_bytes(from),
                                  order_operand(object.asked)};
        (void)call_sixteen(Runtime::AtomicExchange16,
                           common::vspan(given.data(), given.size()), to,
                           std::nullopt);
        return;
    }
    const std::array given = {size_of(object), object.address, from, to,
                              order_of(object.asked)};
    (void)call(Runtime::AtomicExchange,
               common::vspan(given.data(), given.size()), std::nullopt);
}

Value AtomicCode::compare_exchange(const AtomicAccess &object, Value expected,
                                   Value desired)
{
    if (object.lock_free) {
        const Place seen = slot_bits(object, expected);
        const Value wanted = b.load(seen);
        const Value old = b.atomic_compare_exchange(
            object_bits(object), wanted, b.load(slot_bits(object, desired)));
        b.store(seen, old);
        return b.compare(Compare::Eq, old, wanted, false);
    }
    if (is_sixteen(object)) {
        const std::array given = {
            pointer_operand(object.address), pointer_operand(expected),
            sixteen_bytes(desired), order_operand(object.asked),
            order_operand(object.asked_on_failure)};
        return call_sixteen(Runtime::AtomicCompareExchange16,
                            common::vspan(given.data(), given.size()),
                            std::nullopt, Scalar::Bool);
    }
    const std::array given = {size_of(object),
                              object.address,
                              expected,
                              desired,
                              order_of(object.asked),
                              order_of(object.asked_on_failure)};
    return call(Runtime::AtomicCompareExchange,
                common::vspan(given.data(), given.size()), Scalar::Bool);
}

/* (storing even the same value into `expected` would race with another reader) */
Value AtomicCode::exchange_expected(const AtomicAccess &object,
                                    const AtomicValue &type, Value expected,
                                    Value desired)
{
    const bool padded = type.size != object.size;
    /* (libatomic's functions write it on failure alone too) */
    if (!padded && !object.lock_free)
        return compare_exchange(object, expected, desired);
    /* (an _Atomic record's padding is no part of the expected object) */
    Value seen;
    if (padded)
        seen = slot(object);
    else
        seen = b.slot(object.size, object.align);
    b.copy(seen, object.align, expected, type.align, type.size);
    const Value same = compare_exchange(object, seen, desired);
    const Label differs = b.label(), joined = b.label();
    b.branch_if(same, joined, differs);
    b.place(differs);
    b.copy(expected, type.align, seen, object.align, type.size);
    b.branch(joined);
    b.place(joined);
    return same;
}

Value AtomicCode::add(const AtomicAccess &object, Value delta)
{
    return b.atomic_add(object_bits(object), delta);
}

/* ---------------- memory orders ---------------- */

/* [impl.clang]: an order that is no constant is branched on, which goes once the wrapper it is a parameter of
   (std::atomic_ref::store) is inlined.  Only the order that the target has a cheaper instruction for is told apart,
   and at -O0 none is */
AtomicCode::Paths AtomicCode::ordered(Compare is_weak, const AtomicOrder &order,
                                      int64_t than)
{
    const Paths paths = {
        .weak = b.label(), .strong = b.label(), .joined = b.label()};
    b.branch_if(
        b.compare(is_weak, order.value, b.integer(vir::Type::I32, than), true),
        paths.weak, paths.strong);
    b.place(paths.weak);
    return paths;
}

void AtomicCode::load(AtomicAccess object, Value to, const AtomicOrder &order)
{
    object.asked = order;
    AtomicAccess relaxed = object;
    relaxed.order = MemoryOrder::Relaxed;
    if (order.known) {
        load(*order.known == relaxed_order ? relaxed : object, to);
        return;
    }
    /* (arm64 has loads of each order; one of x86-64 is one instruction whatever its order) */
    if (!object.lock_free || !target.is_optimized || !is_arm64()) {
        load(object, to);
        return;
    }
    const Paths paths = ordered(Compare::Eq, order, relaxed_order);
    load(relaxed, to);
    b.branch(paths.joined);
    b.place(paths.strong);
    load(object, to);
    b.branch(paths.joined);
    b.place(paths.joined);
}

void AtomicCode::store(AtomicAccess object, Value from,
                       const AtomicOrder &order)
{
    object.asked = order;
    if (order.known) {
        if (*order.known == relaxed_order)
            object.order = MemoryOrder::Relaxed;
        else if (*order.known != sequential_order)
            object.order = MemoryOrder::Release;
        store(object, from);
        return;
    }
    if (!object.lock_free || !target.is_optimized ||
        vir::target_is_wasm(target.target)) {
        store(object, from);
        return;
    }
    /* (arm64's release store is its sequentially consistent one, x86-64's its relaxed one) */
    AtomicAccess weaker = object;
    weaker.order = MemoryOrder::Release;
    int64_t than = sequential_order;
    Compare is_weak = Compare::Ne;
    if (is_arm64()) {
        than = relaxed_order;
        is_weak = Compare::Eq;
        weaker.order = MemoryOrder::Relaxed;
    }
    const Paths paths = ordered(is_weak, order, than);
    store(weaker, from);
    b.branch(paths.joined);
    b.place(paths.strong);
    store(object, from);
    b.branch(paths.joined);
    b.place(paths.joined);
}

/* ---------------- operations on the value ---------------- */

/* a sum of two narrow integers carries past their type: its low bits, as the type holds them */
Value AtomicCode::truncated(Value v, Scalar held)
{
    if (!scalar_is_float(held) && scalar_size(held) < 4)
        return b.convert(v, Scalar::I32, held);
    return v;
}

static Binary bitwise_operator(Kind kind)
{
    if (kind == Kind::Or)
        return Binary::Or;
    if (kind == Kind::Xor)
        return Binary::Xor;
    return Binary::And;
}

/* min's and max's comparison of the operand with what was there: it replaces that if it holds */
static Compare replacing(Kind kind)
{
    return kind == Kind::Max ? Compare::Gt : Compare::Lt;
}

/* `kind` of `old` and `operand`, scalars of `held` */
Value AtomicCode::combined(Kind kind, Value old, Value operand, Scalar held)
{
    switch (kind) {
    case Kind::Add:
        return b.binary(Binary::Add, old, operand, false, false);
    case Kind::Sub:
        return b.binary(Binary::Sub, old, operand, false, false);
    case Kind::And:
    case Kind::Or:
    case Kind::Xor:
        return b.binary(bitwise_operator(kind), old, operand, false, false);
    case Kind::Nand:
        return b.binary(Binary::Xor,
                        b.binary(Binary::And, old, operand, false, false),
                        b.integer(scalar_type(held), -1), false, false);
    case Kind::Min:
    case Kind::Max:
        break;
    }
    Value replaces =
        b.compare(replacing(kind), operand, old, scalar_is_signed(held));
    /* (a floating one's as fmin and fmax: a NaN is the other value) */
    if (scalar_is_float(held))
        replaces =
            b.binary(Binary::Or, replaces,
                     b.compare(Compare::Ne, old, old, false), false, false);
    const uint32_t bytes = scalar_size(held);
    const Place chosen = {
        .address = b.slot(bytes, bytes), .scalar = held, .align = bytes};
    const Label replace = b.label(), joined = b.label();
    b.store(chosen, old);
    b.branch_if(replaces, replace, joined);
    b.place(replace);
    b.store(chosen, operand);
    b.branch(joined);
    b.place(joined);
    return b.load(chosen);
}

/* the object at `operand` into `made` where it replaces the one at `old`, else that */
void AtomicCode::choose(Value replaces, Value made, Value old, Value operand,
                        uint32_t bytes)
{
    const Label replace = b.label(), joined = b.label();
    b.copy(made, bytes, old, bytes, bytes);
    b.branch_if(replaces, replace, joined);
    b.place(replace);
    b.copy(made, bytes, operand, bytes, bytes);
    b.branch(joined);
    b.place(joined);
}

/* `kind` of the __int128 objects at `old` and `operand`, by their two words, into `made` */
void AtomicCode::combined_words(Kind kind, Value old, Value operand, Value made,
                                bool is_signed)
{
    const Value low = wide().word(old, 0, false);
    const Value high = wide().word(old, 1, false);
    const Value other_low = wide().word(operand, 0, false);
    const Value other_high = wide().word(operand, 1, false);
    switch (kind) {
    case Kind::Add:
    case Kind::Sub: {
        const Binary op = kind == Kind::Add ? Binary::Add : Binary::Sub;
        const Value lower = b.binary(op, low, other_low, false, false);
        const Value upper = b.binary(op, high, other_high, false, false);
        /* (a sum carried if it is below an operand, a difference borrowed if the first is below the second) */
        const Value carried =
            kind == Kind::Add ? b.compare(Compare::Lt, lower, low, false)
                              : b.compare(Compare::Lt, low, other_low, false);
        wide().store(made, lower,
                     b.binary(op, upper,
                              b.convert(carried, Scalar::U32, Scalar::U64),
                              false, false),
                     false);
        return;
    }
    case Kind::Min:
    case Kind::Max: {
        /* by the high word, signed as the type is, or at an equal one by the low word */
        const Compare order = replacing(kind);
        const Value replaces = b.binary(
            Binary::Or, b.compare(order, other_high, high, is_signed),
            b.binary(Binary::And,
                     b.compare(Compare::Eq, other_high, high, false),
                     b.compare(order, other_low, low, false), false, false),
            false, false);
        choose(replaces, made, old, operand, 16);
        return;
    }
    default:
        break;
    }
    const Binary op = bitwise_operator(kind);
    Value lower = b.binary(op, low, other_low, false, false);
    Value upper = b.binary(op, high, other_high, false, false);
    if (kind == Kind::Nand) {
        const Value ones = b.integer(vir::Type::I64, -1);
        lower = b.binary(Binary::Xor, lower, ones, false, false);
        upper = b.binary(Binary::Xor, upper, ones, false, false);
    }
    wide().store(made, lower, upper, false);
}

/* `kind` of the floating-point objects at `old` and `operand` into `made`; min and max as fmin and fmax, a NaN is the
   other */
void AtomicCode::combined_floats(Kind kind, WideKind of, Value old,
                                 Value operand, Value made)
{
    if (kind == Kind::Add || kind == Kind::Sub) {
        const Binary op = kind == Kind::Add ? Binary::Add : Binary::Sub;
        if (!is_half(of)) {
            wide().float_arithmetic(op, of, made, old, operand);
            return;
        }
        /* (a half's sum, computed in float and rounded, is the format's own) */
        const Value left = wide().half_to_float(old, of, Scalar::F32);
        const Value right = wide().half_to_float(operand, of, Scalar::F32);
        wide().half_from_float(made, of, b.binary(op, left, right, true, false),
                               Scalar::F32);
        return;
    }
    const Value replaces =
        b.binary(Binary::Or, wide().compare(replacing(kind), operand, old, of),
                 wide().compare(Compare::Ne, old, old, of), false, false);
    choose(replaces, made, old, operand, wide_bytes(of));
}

bool AtomicCode::fetch_sixteen(Kind kind, const AtomicAccess &object,
                               Value operand, Value old)
{
    Runtime function = Runtime::AtomicFetchAdd16;
    switch (kind) {
    case Kind::Add:
        break;
    case Kind::Sub:
        function = Runtime::AtomicFetchSub16;
        break;
    case Kind::And:
        function = Runtime::AtomicFetchAnd16;
        break;
    case Kind::Or:
        function = Runtime::AtomicFetchOr16;
        break;
    case Kind::Xor:
        function = Runtime::AtomicFetchXor16;
        break;
    case Kind::Nand:
        function = Runtime::AtomicFetchNand16;
        break;
    case Kind::Min:
    case Kind::Max:
        return false;
    }
    if (object.align < 16)
        return false;
    const std::array given = {pointer_operand(object.address),
                              sixteen_bytes(operand),
                              order_operand(object.asked)};
    (void)call_sixteen(function, common::vspan(given.data(), given.size()), old,
                       std::nullopt);
    return true;
}

/* fetch() of a value that is an object of a wide kind */
Value AtomicCode::fetch_wide(const AtomicOperation &operation,
                             const AtomicAccess &object,
                             const AtomicValue &type, Value operand,
                             std::optional<Value> into)
{
    const auto combine = [&](Value old, Value made) {
        if (is_int128(type.wide))
            combined_words(operation.kind, old, operand, made,
                           is_signed_wide(type.wide));
        else
            combined_floats(operation.kind, type.wide, old, operand, made);
    };
    const auto bytes = static_cast<uint32_t>(type.size);
    const Value old = b.slot(bytes, bytes);
    Value made;
    if (is_int128(type.wide) &&
        fetch_sixteen(operation.kind, object, operand, old)) {
        if (operation.after) {
            made = b.slot(16, 16);
            combine(old, made);
        }
    } else {
        load(object, old);
        const Label retry = b.label(), exchanged = b.label();
        b.branch(retry);
        b.place(retry);
        made = b.slot(bytes, bytes);
        combine(old, made);
        b.branch_if(compare_exchange(object, old, made), exchanged, retry);
        b.place(exchanged);
    }
    return value_in(type, operation.after ? made : old, bytes, into);
}

Value AtomicCode::fetch(const AtomicOperation &operation,
                        const AtomicAccess &object, const AtomicValue &type,
                        Value operand, Scalar passed, std::optional<Value> into)
{
    if (!type.scalar)
        return fetch_wide(operation, object, type, operand, into);
    const Kind kind = operation.kind;
    const Scalar held = *type.scalar;
    const auto size = static_cast<uint32_t>(object.size);
    /* (GNU's older ones take the object's own type: its address's bits) */
    if (passed == Scalar::Ptr) {
        operand = b.difference(operand, b.integer(vir::Type::Ptr, 0));
        passed = Scalar::I64;
    }
    /* (the bytes of a pointer and of a bool as an integer) */
    Scalar computed = held;
    if (held == Scalar::Ptr || held == Scalar::Bool)
        computed = atomic_bits(size);
    if (computed != passed)
        operand = b.convert(operand, passed, computed);
    Value result;
    if ((kind == Kind::Add || kind == Kind::Sub) && object.lock_free &&
        !scalar_is_float(held) && held != Scalar::Bool) {
        Value delta = operand;
        if (kind == Kind::Sub)
            delta = b.negate(delta);
        const Scalar bits = atomic_bits(size);
        result = add(object, delta);
        if (operation.after)
            result = truncated(
                b.binary(Binary::Add, result, delta, false, false), bits);
        computed = bits;
    } else if ((kind == Kind::And || kind == Kind::Or || kind == Kind::Xor) &&
               object.lock_free && target.has_wasm_atomics) {
        ::wasm::AtomicBits bits = ::wasm::AtomicBits::And;
        if (kind == Kind::Or)
            bits = ::wasm::AtomicBits::Or;
        else if (kind == Kind::Xor)
            bits = ::wasm::AtomicBits::Xor;
        result = truncated(b.wasm_effect(scalar_type(computed), object.address,
                                         operand, operand,
                                         ::wasm::atomic_bits_row(bits, size)),
                           computed);
        if (operation.after)
            result = combined(kind, result, operand, computed);
    } else {
        const Value expected = b.slot(object.size, object.align);
        load(object, expected);
        const Label retry = b.label(), exchanged = b.label();
        b.branch(retry);
        b.place(retry);
        const Value old = b.load(
            {.address = expected, .scalar = computed, .align = object.align});
        const Value made =
            truncated(combined(kind, old, operand, computed), computed);
        const Value desired = slot(object);
        b.store({.address = desired, .scalar = computed, .align = object.align},
                made);
        b.branch_if(compare_exchange(object, expected, desired), exchanged,
                    retry);
        b.place(exchanged);
        result = operation.after ? made : old;
    }
    if (held == Scalar::Ptr)
        return to_pointer(result);
    if (computed != held)
        return b.convert(result, computed, held);
    return result;
}

Value AtomicCode::test_and_set(Value address)
{
    const AtomicAccess byte = {
        .address = address, .size = 1, .align = 1, .sized = true};
    const Place bits = {.scalar = Scalar::U8, .align = 1};
    Place given = bits, old = bits;
    given.address = slot(byte);
    b.store(given, b.integer(vir::Type::I32, 1));
    old.address = b.slot(1, 1);
    exchange(byte, given.address, old.address);
    return b.compare(Compare::Ne, b.load(old), b.integer(vir::Type::I32, 0),
                     false);
}

void AtomicCode::clear(Value address, const AtomicOrder &order)
{
    const AtomicAccess byte = {
        .address = address, .size = 1, .align = 1, .sized = true};
    store(byte, slot(byte), order);
}

} // namespace codegen::gen

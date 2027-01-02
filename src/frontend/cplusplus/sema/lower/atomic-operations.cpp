/*
 * atomic-operations.cpp: [impl.clang] the calls of the atomic builtins,
 * GNU's __atomic_ and __sync_ ones and C11's __c11_atomic_ ones
 * (atomic-builtins.cpp their signatures), on the objects of
 * atomic-values.cpp.  A load or a store has the memory order asked for;
 * every other operation is sequentially consistent, which is stronger than
 * any.
 */
module;

#include <algorithm>
#include <array>
#include <optional>
#include <stdint.h>
#include <string_view>
#include "common/fail.h"

module cplusplus;

import :internal;
import :lower;

extern "C++" {

namespace cplusplus::sema
{

using codegen::gen::Binary;
using codegen::gen::Compare;
using codegen::gen::FunctionBuilder;
using codegen::gen::is_half;
using codegen::gen::is_int128;
using codegen::gen::Place;
using codegen::gen::Scalar;
using codegen::gen::Value;
using codegen::gen::wide_bytes;
using codegen::gen::WideKind;
using codegen::gen::WideOperand;

struct AtomicOperation {
    enum class Kind : uint8_t { Add, Sub, And, Or, Xor, Nand, Min, Max };
    Kind kind = Kind::Add;
    /* the value after the operation, not the one before it */
    bool after = false;
    /* C11's: a pointer moves by its elements */
    bool elements = false;
};

/* an argument of an atomic builtin, evaluated */
struct AtomicArgument {
    Expression written;
    codegen::gen::Value value;
};

/* The alignment an atomic builtin's pointer argument is known to have
   beyond its pointee type's, as clang reads it from the expression
   ([impl.clang]): of the object whose address it is, a declared variable or
   a member at its offset, through subscripts and qualification
   conversions.  0 where only the type says: a pointer's or reference's
   value, a cast, a conditional or comma, which is never more than clang
   assumes */
static uint32_t pointer_alignment(Context &context, Expression e);

/* ... of the object a glvalue designates */
static uint32_t object_alignment(Context &context, Expression e)
{
    switch (e.kind()) {
    case ExpressionKind::Name: {
        auto variable = e.named().as_variable();
        if (!variable || variable->type().as_reference() || variable->binding())
            return 0;
        auto layout = context.layout(variable->type());
        if (!layout)
            return 0;
        return std::max(layout->alignment,
                        variable->symbol_attributes().alignment);
    }
    case ExpressionKind::Member: {
        DataMember member = e.accessed_member();
        if (member.type().as_reference())
            return 0;
        uint32_t of = object_alignment(context, e.object());
        if (!of) {
            auto layout = context.layout(e.object().type());
            if (!layout)
                return 0;
            of = layout->alignment;
        }
        return alignment_past(of, member.offset());
    }
    case ExpressionKind::Indirection:
        return pointer_alignment(context, e.operand());
    default:
        return 0;
    }
}

static uint32_t pointer_alignment(Context &context, Expression e)
{
    switch (e.kind()) {
    case ExpressionKind::AddressOf:
        return object_alignment(context, e.operand());
    case ExpressionKind::Conversion: {
        if (e.conversion() == ConversionKind::ArrayToPointer)
            return object_alignment(context, e.operand());
        auto to = e.type().as_pointer();
        auto from = e.operand().type().as_pointer();
        if (e.is_explicit() || !to || !from ||
            to->pointee().unqualified() != from->pointee().unqualified())
            return 0;
        return pointer_alignment(context, e.operand());
    }
    case ExpressionKind::Binary: {
        BinaryOperator op = e.binary_operator();
        if (op != BinaryOperator::Add && op != BinaryOperator::Subtract)
            return 0;
        Expression base = e.left();
        if (!base.type().as_pointer())
            base = e.right();
        auto pointer = base.type().as_pointer();
        if (!pointer)
            return 0;
        uint32_t known = pointer_alignment(context, base);
        auto element = context.layout(pointer->pointee());
        if (!known || !element)
            return 0;
        return alignment_past(known, element->size);
    }
    default:
        return 0;
    }
}

static Optional<AtomicOperation> atomic_operation_of(BuiltinId id)
{
    using Kind = AtomicOperation::Kind;
    switch (id) {
    case BuiltinId::AtomicFetchAdd:
    case BuiltinId::SyncFetchAndAdd:
        return AtomicOperation{.kind = Kind::Add};
    case BuiltinId::AtomicFetchAddElements:
        return AtomicOperation{.kind = Kind::Add, .elements = true};
    case BuiltinId::AtomicFetchSub:
    case BuiltinId::SyncFetchAndSub:
        return AtomicOperation{.kind = Kind::Sub};
    case BuiltinId::AtomicFetchSubElements:
        return AtomicOperation{.kind = Kind::Sub, .elements = true};
    case BuiltinId::AtomicFetchAnd:
    case BuiltinId::SyncFetchAndAnd:
        return AtomicOperation{.kind = Kind::And};
    case BuiltinId::AtomicFetchOr:
    case BuiltinId::SyncFetchAndOr:
        return AtomicOperation{.kind = Kind::Or};
    case BuiltinId::AtomicFetchXor:
    case BuiltinId::SyncFetchAndXor:
        return AtomicOperation{.kind = Kind::Xor};
    case BuiltinId::AtomicFetchNand:
    case BuiltinId::SyncFetchAndNand:
        return AtomicOperation{.kind = Kind::Nand};
    case BuiltinId::AtomicFetchMin:
    case BuiltinId::SyncFetchAndMin:
        return AtomicOperation{.kind = Kind::Min};
    case BuiltinId::AtomicFetchMax:
    case BuiltinId::SyncFetchAndMax:
        return AtomicOperation{.kind = Kind::Max};
    case BuiltinId::AtomicAddFetch:
    case BuiltinId::SyncAddAndFetch:
        return AtomicOperation{.kind = Kind::Add, .after = true};
    case BuiltinId::AtomicSubFetch:
    case BuiltinId::SyncSubAndFetch:
        return AtomicOperation{.kind = Kind::Sub, .after = true};
    case BuiltinId::AtomicAndFetch:
    case BuiltinId::SyncAndAndFetch:
        return AtomicOperation{.kind = Kind::And, .after = true};
    case BuiltinId::AtomicOrFetch:
    case BuiltinId::SyncOrAndFetch:
        return AtomicOperation{.kind = Kind::Or, .after = true};
    case BuiltinId::AtomicXorFetch:
    case BuiltinId::SyncXorAndFetch:
        return AtomicOperation{.kind = Kind::Xor, .after = true};
    case BuiltinId::AtomicNandFetch:
    case BuiltinId::SyncNandAndFetch:
        return AtomicOperation{.kind = Kind::Nand, .after = true};
    case BuiltinId::AtomicMinFetch:
        return AtomicOperation{.kind = Kind::Min, .after = true};
    case BuiltinId::AtomicMaxFetch:
        return AtomicOperation{.kind = Kind::Max, .after = true};
    default:
        return none_value;
    }
}

/* a sum of two narrow integers carries past their type: its low bits, as
   the type holds them */
static Value atomic_truncated(Value v, Scalar held, FunctionBuilder &b)
{
    if (!codegen::gen::scalar_is_float(held) &&
        codegen::gen::scalar_size(held) < 4)
        return b.convert(v, Scalar::I32, held);
    return v;
}

/* what `operation` makes of `old` and `operand`, scalars of `held` */
Value Lowering::atomic_combined(const AtomicOperation &operation, Value old,
                                Value operand, Scalar held, FunctionBuilder &b)
{
    using Kind = AtomicOperation::Kind;
    switch (operation.kind) {
    case Kind::Add:
        return b.binary(Binary::Add, old, operand, false, false);
    case Kind::Sub:
        return b.binary(Binary::Sub, old, operand, false, false);
    case Kind::And:
        return b.binary(Binary::And, old, operand, false, false);
    case Kind::Or:
        return b.binary(Binary::Or, old, operand, false, false);
    case Kind::Xor:
        return b.binary(Binary::Xor, old, operand, false, false);
    case Kind::Nand: {
        Value both = b.binary(Binary::And, old, operand, false, false);
        return b.binary(Binary::Xor, both,
                        b.integer(codegen::gen::scalar_type(held), -1), false,
                        false);
    }
    case Kind::Min:
    case Kind::Max:
        break;
    }
    Compare order = Compare::Lt;
    if (operation.kind == Kind::Max)
        order = Compare::Gt;
    Value replaces =
        b.compare(order, operand, old, codegen::gen::scalar_is_signed(held));
    /* (a floating one's as fmin and fmax: a NaN is the other value) */
    if (codegen::gen::scalar_is_float(held))
        replaces =
            b.binary(Binary::Or, replaces,
                     b.compare(Compare::Ne, old, old, false), false, false);
    uint32_t bytes = codegen::gen::scalar_size(held);
    Place chosen{
        .address = b.slot(bytes, bytes), .scalar = held, .align = bytes};
    codegen::gen::Label replace = b.label();
    codegen::gen::Label joined = b.label();
    b.store(chosen, old);
    b.branch_if(replaces, replace, joined);
    b.place(replace);
    b.store(chosen, operand);
    b.branch(joined);
    b.place(joined);
    return b.load(chosen);
}

/* `operation` of the __int128 objects at `old` and `operand`, by their two
   words, into `made` */
void Lowering::atomic_combined_wide(const AtomicOperation &operation, Value old,
                                    Value operand, Value made, bool is_signed,
                                    FunctionBuilder &b)
{
    using Kind = AtomicOperation::Kind;
    Value low = wide(b).word(old, 0, false);
    Value high = wide(b).word(old, 1, false);
    Value other_low = wide(b).word(operand, 0, false);
    Value other_high = wide(b).word(operand, 1, false);
    auto carried = [&](Value x, Value than) {
        return b.convert(b.compare(Compare::Lt, x, than, false), Scalar::U32,
                         Scalar::U64);
    };
    Binary bits = Binary::And;
    switch (operation.kind) {
    case Kind::Add: {
        Value sum = b.binary(Binary::Add, low, other_low, false, false);
        Value upper = b.binary(Binary::Add, high, other_high, false, false);
        upper = b.binary(Binary::Add, upper, carried(sum, low), false, false);
        wide(b).store(made, sum, upper, false);
        return;
    }
    case Kind::Sub: {
        Value upper = b.binary(Binary::Sub, high, other_high, false, false);
        upper =
            b.binary(Binary::Sub, upper, carried(low, other_low), false, false);
        wide(b).store(made, b.binary(Binary::Sub, low, other_low, false, false),
                      upper, false);
        return;
    }
    case Kind::Min:
    case Kind::Max: {
        /* the other is taken where it is less (greater): by its high word,
           signed as the type is, or at an equal one by its low word */
        Compare order = Compare::Lt;
        if (operation.kind == Kind::Max)
            order = Compare::Gt;
        Value replaces = b.binary(
            Binary::Or, b.compare(order, other_high, high, is_signed),
            b.binary(Binary::And,
                     b.compare(Compare::Eq, other_high, high, false),
                     b.compare(order, other_low, low, false), false, false),
            false, false);
        codegen::gen::Label replace = b.label();
        codegen::gen::Label joined = b.label();
        b.copy(made, 16, old, 16, 16);
        b.branch_if(replaces, replace, joined);
        b.place(replace);
        b.copy(made, 16, operand, 16, 16);
        b.branch(joined);
        b.place(joined);
        return;
    }
    case Kind::Or:
        bits = Binary::Or;
        break;
    case Kind::Xor:
        bits = Binary::Xor;
        break;
    case Kind::And:
    case Kind::Nand:
        break;
    }
    Value lower = b.binary(bits, low, other_low, false, false);
    Value upper = b.binary(bits, high, other_high, false, false);
    if (operation.kind == Kind::Nand) {
        Value ones = b.integer(vir::Type::I64, -1);
        lower = b.binary(Binary::Xor, lower, ones, false, false);
        upper = b.binary(Binary::Xor, upper, ones, false, false);
    }
    wide(b).store(made, lower, upper, false);
}

/* libatomic's own operation of a 16-byte integer: none of min and max */
static const char *sixteen_fetch(AtomicOperation::Kind kind)
{
    using Kind = AtomicOperation::Kind;
    switch (kind) {
    case Kind::Add:
        return "__atomic_fetch_add_16";
    case Kind::Sub:
        return "__atomic_fetch_sub_16";
    case Kind::And:
        return "__atomic_fetch_and_16";
    case Kind::Or:
        return "__atomic_fetch_or_16";
    case Kind::Xor:
        return "__atomic_fetch_xor_16";
    case Kind::Nand:
        return "__atomic_fetch_nand_16";
    case Kind::Min:
    case Kind::Max:
        break;
    }
    return "";
}

/* what `operation` makes of the floating-point objects, held by their
   address, at `old` and `operand`, into `made`; min and max as fmin and fmax, a NaN the other */
void Lowering::atomic_combined_floating(const AtomicOperation &operation,
                                        WideKind kind, Value old, Value operand,
                                        Value made, FunctionBuilder &b)
{
    using Kind = AtomicOperation::Kind;
    uint32_t bytes = wide_bytes(kind);
    /* (a half's sum, computed in float and rounded, is the format's own) */
    if (is_half(kind) &&
        (operation.kind == Kind::Add || operation.kind == Kind::Sub)) {
        Binary op = Binary::Add;
        if (operation.kind == Kind::Sub)
            op = Binary::Sub;
        Value left = wide(b).half_to_float(old, kind, Scalar::F32);
        Value right = wide(b).half_to_float(operand, kind, Scalar::F32);
        wide(b).half_from_float(
            made, kind, b.binary(op, left, right, true, false), Scalar::F32);
        return;
    }
    if (operation.kind == Kind::Add) {
        wide(b).float_arithmetic(Binary::Add, kind, made, old, operand);
        return;
    }
    if (operation.kind == Kind::Sub) {
        wide(b).float_arithmetic(Binary::Sub, kind, made, old, operand);
        return;
    }
    Compare order = Compare::Lt;
    if (operation.kind == Kind::Max)
        order = Compare::Gt;
    Value replaces =
        b.binary(Binary::Or, wide(b).compare(order, operand, old, kind),
                 wide(b).compare(Compare::Ne, old, old, kind), false, false);
    codegen::gen::Label replace = b.label();
    codegen::gen::Label joined = b.label();
    b.copy(made, bytes, old, bytes, bytes);
    b.branch_if(replaces, replace, joined);
    b.place(replace);
    b.copy(made, bytes, operand, bytes, bytes);
    b.branch(joined);
    b.place(joined);
}

/* atomic_fetch() of a 16-byte or half, whose value is its object */
Value Lowering::atomic_fetch_wide(const AtomicOperation &operation,
                                  const AtomicAccess &access, Type value,
                                  Value operand, Optional<Value> into,
                                  FunctionBuilder &b)
{
    WideKind kind = wide_kind(value);
    bool is_signed =
        is_int128(kind) && context.is_signed(value.representation());
    auto combined = [&](Value old, Value made) {
        if (is_int128(kind))
            atomic_combined_wide(operation, old, operand, made, is_signed, b);
        else
            atomic_combined_floating(operation, kind, old, operand, made, b);
    };
    const char *function = sixteen_fetch(operation.kind);
    auto bytes = static_cast<uint32_t>(context.layout(value)->size);
    Value from = b.slot(bytes, bytes);
    Value desired;
    if (is_int128(kind) && *function && access.align >= 16) {
        std::array given = {
            WideOperand{.value = access.address, .scalar = Scalar::Ptr},
            sixteen_bytes(operand), memory_order(b)};
        (void)atomic_sixteen(function, {given.data(), given.size()}, from,
                             std::nullopt, b);
        desired = b.slot(16, 16);
        if (operation.after)
            combined(from, desired);
    } else {
        atomic_load_into(access, from, b);
        codegen::gen::Label retry = b.label();
        codegen::gen::Label exchanged = b.label();
        b.branch(retry);
        b.place(retry);
        desired = b.slot(bytes, bytes);
        combined(from, desired);
        b.branch_if(atomic_compare_exchange_from(access, from, desired, b),
                    exchanged, retry);
        b.place(exchanged);
    }
    if (operation.after)
        from = desired;
    return atomic_result(value, from, bytes, into, b);
}

/* a fetch-and-op or op-and-fetch of the object `access`, of the value type
   `value`; `operand` as its parameter passes it */
Value Lowering::atomic_fetch(const AtomicOperation &operation,
                             const AtomicAccess &access, Type value,
                             Value operand, Scalar passed, Optional<Value> into,
                             FunctionBuilder &b)
{
    using Kind = AtomicOperation::Kind;
    bool adds = operation.kind == Kind::Add || operation.kind == Kind::Sub;
    if (is_wide(value))
        return atomic_fetch_wide(operation, access, value, operand, into, b);
    Scalar held = *scalar_of(value);
    bool moves = value.as_pointer() && adds;
    /* (a pointer moves by bytes; C11's by its elements) */
    if (moves && operation.elements) {
        auto element = context.layout(value.as_pointer()->pointee());
        operand = b.binary(
            Binary::Mul, b.convert(operand, passed, Scalar::I64),
            b.integer(vir::Type::I64, static_cast<int64_t>(element->size)),
            false, false);
        passed = Scalar::I64;
    }
    /* (GNU's older ones take the object's own type: its address's bits) */
    if (passed == Scalar::Ptr) {
        operand = b.difference(operand, b.integer(vir::Type::Ptr, 0));
        passed = Scalar::I64;
    }
    bool integer = value.is_integral() || value.is_enumeration() || moves;
    if (adds && integer && access.lock_free &&
        value.fundamental_type() != FundamentalType::Bool) {
        auto size = static_cast<uint32_t>(access.size);
        Scalar bits = atomic_bits(size);
        Value delta = b.convert(operand, passed, bits);
        if (operation.kind == Kind::Sub)
            delta = b.negate(delta);
        Value old = b.atomic_add({.address = access.address,
                                  .scalar = bits,
                                  .align = size,
                                  .is_volatile = access.is_volatile},
                                 delta);
        if (operation.after)
            old = atomic_truncated(
                b.binary(Binary::Add, old, delta, false, false), bits, b);
        if (moves)
            return b.offset(b.integer(vir::Type::Ptr, 0),
                            from_word(old, false, b));
        return b.convert(old, bits, held);
    }
    /* (the bytes of a pointer and of a bool as an integer) */
    Scalar computed = held;
    if (held == Scalar::Ptr)
        computed = atomic_bits(word_bytes());
    if (held == Scalar::Bool)
        computed = Scalar::U8;
    if (computed != passed)
        operand = b.convert(operand, passed, computed);
    bool bitwise = operation.kind == Kind::And || operation.kind == Kind::Or ||
                   operation.kind == Kind::Xor;
    if (bitwise && access.lock_free && back_end.has_wasm_atomics()) {
        ::wasm::AtomicBits bits = ::wasm::AtomicBits::And;
        if (operation.kind == Kind::Or)
            bits = ::wasm::AtomicBits::Or;
        else if (operation.kind == Kind::Xor)
            bits = ::wasm::AtomicBits::Xor;
        auto size = static_cast<uint32_t>(access.size);
        Value old =
            atomic_truncated(b.wasm_effect(codegen::gen::scalar_type(computed),
                                           access.address, operand, operand,
                                           ::wasm::atomic_bits_row(bits, size)),
                             computed, b);
        if (operation.after)
            old = atomic_combined(operation, old, operand, computed, b);
        if (held == Scalar::Ptr)
            return b.offset(b.integer(vir::Type::Ptr, 0),
                            from_word(old, false, b));
        if (computed != held)
            return b.convert(old, computed, held);
        return old;
    }
    Value expected = b.slot(access.size, access.align);
    atomic_load_into(access, expected, b);
    codegen::gen::Label retry = b.label();
    codegen::gen::Label exchanged = b.label();
    b.branch(retry);
    b.place(retry);
    Value old = b.load(
        {.address = expected, .scalar = computed, .align = access.align});
    Value made = atomic_truncated(
        atomic_combined(operation, old, operand, computed, b), computed, b);
    Value desired = atomic_slot(access, b);
    b.store({.address = desired, .scalar = computed, .align = access.align},
            made);
    b.branch_if(atomic_compare_exchange_from(access, expected, desired, b),
                exchanged, retry);
    b.place(exchanged);
    Value result = old;
    if (operation.after)
        result = made;
    if (held == Scalar::Ptr)
        return b.offset(b.integer(vir::Type::Ptr, 0),
                        from_word(result, false, b));
    if (computed != held)
        return b.convert(result, computed, held);
    return result;
}

/* the value of `argument`, of the object's type, in a slot of the object's
   size */
Value Lowering::atomic_operand_slot(const AtomicAccess &access,
                                    Expression argument, Value given,
                                    FunctionBuilder &b)
{
    Value slot = atomic_slot(access, b);
    if (Optional<Scalar> scalar = scalar_of(argument.type()))
        b.store({.address = slot, .scalar = *scalar, .align = access.align},
                given);
    else
        b.copy(slot, access.align, given,
               context.layout(argument.type())->alignment,
               context.layout(argument.type())->size);
    return slot;
}

void Lowering::atomic_exchange_from(const AtomicAccess &access, Value from,
                                    Value to, FunctionBuilder &b)
{
    if (access.lock_free) {
        auto size = static_cast<uint32_t>(access.size);
        Scalar bits = atomic_bits(size);
        Value old = b.atomic_exchange(
            {.address = access.address,
             .scalar = bits,
             .align = size,
             .is_volatile = access.is_volatile},
            b.load({.address = from, .scalar = bits, .align = size}));
        b.store({.address = to, .scalar = bits, .align = size}, old);
        return;
    }
    if (access.sized && access.size == 16 && access.align >= 16) {
        std::array given = {
            WideOperand{.value = access.address, .scalar = Scalar::Ptr},
            sixteen_bytes(from), memory_order(b)};
        (void)atomic_sixteen("__atomic_exchange_16",
                             {given.data(), given.size()}, to, std::nullopt, b);
        return;
    }
    std::array given = {
        b.integer(vir::Type::I64, static_cast<int64_t>(access.size)),
        access.address, from, to, b.integer(vir::Type::I32, 5)};
    (void)runtime_call("__atomic_exchange", {given.data(), given.size()},
                       none_value, false, b);
}

/* __atomic_compare_exchange and its _n: `expected` an object of the value's
   type, `desired`'s bytes in a slot.  Only a failed exchange writes
   `expected`: storing even the same value would race with another reader */
Value Lowering::atomic_exchange_expected(const AtomicAccess &access, Type value,
                                         Value expected, Value desired,
                                         FunctionBuilder &b)
{
    ObjectLayout layout = *context.layout(value);
    bool padded = layout.size != access.size;
    /* (libatomic's functions write it on failure alone too) */
    if (!padded && !access.lock_free)
        return atomic_compare_exchange_from(access, expected, desired, b);
    /* (an _Atomic class's padding is no part of the expected object) */
    Value seen;
    if (padded)
        seen = atomic_slot(access, b);
    else
        seen = b.slot(access.size, access.align);
    b.copy(seen, access.align, expected, layout.alignment, layout.size);
    Value same = atomic_compare_exchange_from(access, seen, desired, b);
    codegen::gen::Label differs = b.label();
    codegen::gen::Label joined = b.label();
    b.branch_if(same, joined, differs);
    b.place(differs);
    b.copy(expected, layout.alignment, seen, access.align, layout.size);
    b.branch(joined);
    b.place(joined);
    return same;
}

/* the value in the slot `from`, a scalar's read or a class's copied into
   `into` */
Value Lowering::atomic_result(Type value, Value from, uint32_t align,
                              Optional<Value> into, FunctionBuilder &b)
{
    if (Optional<Scalar> scalar = scalar_of(value))
        return b.load({.address = from, .scalar = *scalar, .align = align});
    Value object = into.value_or(Value{});
    if (!into)
        object = temporary(value, b);
    ObjectLayout layout = *context.layout(value);
    b.copy(object, layout.alignment, from, align, layout.size);
    return object;
}

/* arm64 has loads and stores of each order */
static bool is_arm64(vir::Target target)
{
    return target == vir::Target::A64Linux ||
           target == vir::Target::A64Darwin ||
           target == vir::Target::A64Windows;
}

/* the values of the __ATOMIC_ macros */
static constexpr int64_t relaxed_order = 0, sequential_order = 5;

/* [impl.clang]: an order that is no constant is branched on, which goes once
   the wrapper it is a parameter of (std::atomic_ref::store) is inlined.  Only
   the order that the target has a cheaper instruction for is told apart, and
   at -O0 none is */
void Lowering::atomic_load_ordered(AtomicAccess object, Value to,
                                   Expression written, Value order,
                                   FunctionBuilder &b)
{
    using codegen::gen::MemoryOrder;
    AtomicAccess relaxed = object;
    relaxed.order = MemoryOrder::Relaxed;
    if (auto known = constant(written)) {
        if (*known == relaxed_order)
            object = relaxed;
        atomic_load_into(object, to, b);
        return;
    }
    /* (a load of x86-64 is one instruction whatever its order) */
    if (!object.lock_free || back_end.is_unoptimized() ||
        !is_arm64(back_end.target())) {
        atomic_load_into(object, to, b);
        return;
    }
    codegen::gen::Label weak = b.label(), strong = b.label(),
                        joined = b.label();
    b.branch_if(b.compare(Compare::Eq, order,
                          b.integer(vir::Type::I32, relaxed_order), true),
                weak, strong);
    b.place(weak);
    atomic_load_into(relaxed, to, b);
    b.branch(joined);
    b.place(strong);
    atomic_load_into(object, to, b);
    b.branch(joined);
    b.place(joined);
}

void Lowering::atomic_store_ordered(AtomicAccess object, Value from,
                                    Expression written, Value order,
                                    FunctionBuilder &b)
{
    using codegen::gen::MemoryOrder;
    AtomicAccess weaker = object;
    if (auto known = constant(written)) {
        if (*known == relaxed_order)
            object.order = MemoryOrder::Relaxed;
        else if (*known != sequential_order)
            object.order = MemoryOrder::Release;
        atomic_store_from(object, from, b);
        return;
    }
    if (!object.lock_free || back_end.is_unoptimized() ||
        vir::target_is_wasm(back_end.target())) {
        atomic_store_from(object, from, b);
        return;
    }
    /* (arm64's release store is its sequentially consistent one, x86-64's its
       relaxed one) */
    codegen::gen::Label weak = b.label(), strong = b.label(),
                        joined = b.label();
    int64_t asked = sequential_order;
    Compare is_weak = Compare::Ne;
    weaker.order = MemoryOrder::Release;
    if (is_arm64(back_end.target())) {
        asked = relaxed_order;
        is_weak = Compare::Eq;
        weaker.order = MemoryOrder::Relaxed;
    }
    b.branch_if(
        b.compare(is_weak, order, b.integer(vir::Type::I32, asked), true), weak,
        strong);
    b.place(weak);
    atomic_store_from(weaker, from, b);
    b.branch(joined);
    b.place(strong);
    atomic_store_from(object, from, b);
    b.branch(joined);
    b.place(joined);
}

/* [impl.clang]: a call of an atomic builtin */
Value Lowering::atomic_call(Expression e, FunctionBuilder &b,
                            Optional<Value> into)
{
    BuiltinId id = e.called().builtin();
    Value none = b.integer(vir::Type::I32, 0);
    ScratchFrame<AtomicArgument> operands(context.scratch);
    for (Expression argument : e.arguments()) {
        Value value;
        if (scalar_of(argument.type())) {
            value = expression(argument, b);
        } else {
            value = temporary(argument.type(), b);
            initialize_object(argument, value, false, b);
        }
        operands.append({.written = argument, .value = value});
    }
    if (id == BuiltinId::AtomicTestAndSet || id == BuiltinId::AtomicClear) {
        AtomicAccess byte{
            .address = operands[0].value, .size = 1, .align = 1, .sized = true};
        Value given = atomic_slot(byte, b);
        if (id == BuiltinId::AtomicClear) {
            atomic_store_ordered(byte, given, operands[1].written,
                                 operands[1].value, b);
            return none;
        }
        b.store({.address = given, .scalar = Scalar::U8, .align = 1},
                b.integer(vir::Type::I32, 1));
        Value old = b.slot(1, 1);
        atomic_exchange_from(byte, given, old, b);
        return b.compare(
            Compare::Ne,
            b.load({.address = old, .scalar = Scalar::U8, .align = 1}), none,
            false);
    }
    Type object = operands[0].written.type().as_pointer()->pointee();
    Type value = object.atomic_value();
    Optional<uint32_t> known;
    if (uint32_t of = pointer_alignment(context, operands[0].written))
        known = of;
    AtomicAccess access = atomic_access(object, operands[0].value, known);
    access.sized = true;
    if (Optional<AtomicOperation> operation = atomic_operation_of(id))
        return atomic_fetch(
            *operation, access, value, operands[1].value,
            scalar_of(operands[1].written.type()).value_or(Scalar::Ptr), into,
            b);
    switch (id) {
    /* [ext:clang_atomic]: an initialization, which is not atomic */
    case BuiltinId::AtomicInit:
        if (Optional<Scalar> scalar = scalar_of(value)) {
            b.store({.address = operands[0].value,
                     .scalar = *scalar,
                     .align = access.align,
                     .is_volatile = access.is_volatile},
                    operands[1].value);
        } else {
            b.copy(operands[0].value, access.align,
                   atomic_operand_slot(access, operands[1].written,
                                       operands[1].value, b),
                   access.align, access.size);
        }
        return none;
    case BuiltinId::AtomicLoad:
        atomic_load_ordered(access, operands[1].value, operands[2].written,
                            operands[2].value, b);
        return none;
    case BuiltinId::AtomicLoadN: {
        Value loaded = b.slot(access.size, access.align);
        atomic_load_ordered(access, loaded, operands[1].written,
                            operands[1].value, b);
        return atomic_result(value, loaded, access.align, into, b);
    }
    case BuiltinId::AtomicStore:
        atomic_store_ordered(access, operands[1].value, operands[2].written,
                             operands[2].value, b);
        return none;
    case BuiltinId::AtomicStoreN:
        atomic_store_ordered(access,
                             atomic_operand_slot(access, operands[1].written,
                                                 operands[1].value, b),
                             operands[2].written, operands[2].value, b);
        return none;
    case BuiltinId::AtomicExchange:
        atomic_exchange_from(access, operands[1].value, operands[2].value, b);
        return none;
    case BuiltinId::AtomicExchangeN:
    case BuiltinId::SyncSwap:
    case BuiltinId::SyncLockTestAndSet: {
        Value old = b.slot(access.size, access.align);
        atomic_exchange_from(access,
                             atomic_operand_slot(access, operands[1].written,
                                                 operands[1].value, b),
                             old, b);
        return atomic_result(value, old, access.align, into, b);
    }
    case BuiltinId::AtomicCompareExchange:
        return atomic_exchange_expected(access, value, operands[1].value,
                                        operands[2].value, b);
    case BuiltinId::AtomicCompareExchangeN:
        return atomic_exchange_expected(
            access, value, operands[1].value,
            atomic_operand_slot(access, operands[2].written, operands[2].value,
                                b),
            b);
    case BuiltinId::SyncValCompareAndSwap:
    case BuiltinId::SyncBoolCompareAndSwap: {
        Value expected = atomic_operand_slot(access, operands[1].written,
                                             operands[1].value, b);
        Value same = atomic_compare_exchange_from(
            access, expected,
            atomic_operand_slot(access, operands[2].written, operands[2].value,
                                b),
            b);
        if (id == BuiltinId::SyncBoolCompareAndSwap)
            return same;
        return atomic_result(value, expected, access.align, into, b);
    }
    case BuiltinId::SyncLockRelease:
        access.order = codegen::gen::MemoryOrder::Release;
        atomic_store_from(access, atomic_slot(access, b), b);
        return none;
    default:
        VBUG("an atomic builtin with no lowering");
    }
}

} // namespace cplusplus::sema

} // extern "C++"

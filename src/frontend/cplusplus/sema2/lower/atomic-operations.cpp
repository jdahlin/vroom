/*
 * atomic-operations.cpp: [impl.clang] GNU's atomic builtins
 * (builtin-code.h).  Every access is sequentially consistent, which is
 * stronger than any memory order asked for.
 */
#include "builtin-code.h"

namespace cplusplus::sema2
{

using codegen::gen::Place;
using codegen::gen::Scalar;
using codegen::gen::Value;

static Scalar unsigned_scalar(uint32_t size)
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

Place BuiltinCode::place(const Atomic &object, Value at)
{
    return {.address = at,
            .scalar = unsigned_scalar(object.size),
            .align = object.size};
}

/* the operand's bits, as an integer of the object's size */
Value BuiltinCode::to_bits(const Atomic &object, Value v)
{
    if (object.held == Scalar::Ptr)
        return b.difference(v, b.integer(vir::Type::Ptr, 0));
    return b.convert(v, object.held, unsigned_scalar(object.size));
}

/* (SPEC-vir.md: a narrow atomic gives its bytes zero-extended) */
Value BuiltinCode::from_bits(const Atomic &object, Value v)
{
    if (object.held == Scalar::Ptr)
        return b.offset(b.integer(vir::Type::Ptr, 0), v);
    return b.convert(v, unsigned_scalar(object.size), object.held);
}

/* what an operation of 32 bits left of a narrow object */
Value BuiltinCode::narrowed(const Atomic &object, Value v)
{
    if (object.size >= 4)
        return v;
    return b.convert(v, Scalar::U32, unsigned_scalar(object.size));
}

void BuiltinCode::atomic_store(const Atomic &object, Value v)
{
    b.atomic_store(place(object, object.at), to_bits(object, v));
}

Value BuiltinCode::atomic_load(const Atomic &object)
{
    return from_bits(object, b.atomic_load(place(object, object.at)));
}

Value BuiltinCode::atomic_exchange(const Atomic &object, Value v)
{
    return from_bits(object, b.atomic_exchange(place(object, object.at),
                                               to_bits(object, v)));
}

struct AtomicOperation {
    enum class Kind : uint8_t { Add, Sub, And, Or, Xor, Nand, Min, Max };
    Kind kind = Kind::Add;
    /* the value after the operation, not the one before it */
    bool after = false;
};

static AtomicOperation atomic_operation_of(BuiltinId id)
{
    using Kind = AtomicOperation::Kind;
    switch (id) {
    case BuiltinId::AtomicFetchAdd:
    case BuiltinId::SyncFetchAndAdd:
        return {.kind = Kind::Add};
    case BuiltinId::AtomicFetchSub:
    case BuiltinId::SyncFetchAndSub:
        return {.kind = Kind::Sub};
    case BuiltinId::AtomicFetchAnd:
    case BuiltinId::SyncFetchAndAnd:
        return {.kind = Kind::And};
    case BuiltinId::AtomicFetchOr:
    case BuiltinId::SyncFetchAndOr:
        return {.kind = Kind::Or};
    case BuiltinId::AtomicFetchXor:
    case BuiltinId::SyncFetchAndXor:
        return {.kind = Kind::Xor};
    case BuiltinId::AtomicFetchNand:
    case BuiltinId::SyncFetchAndNand:
        return {.kind = Kind::Nand};
    case BuiltinId::AtomicFetchMin:
    case BuiltinId::SyncFetchAndMin:
        return {.kind = Kind::Min};
    case BuiltinId::AtomicFetchMax:
    case BuiltinId::SyncFetchAndMax:
        return {.kind = Kind::Max};
    case BuiltinId::AtomicAddFetch:
    case BuiltinId::SyncAddAndFetch:
        return {.kind = Kind::Add, .after = true};
    case BuiltinId::AtomicSubFetch:
    case BuiltinId::SyncSubAndFetch:
        return {.kind = Kind::Sub, .after = true};
    case BuiltinId::AtomicAndFetch:
    case BuiltinId::SyncAndAndFetch:
        return {.kind = Kind::And, .after = true};
    case BuiltinId::AtomicOrFetch:
    case BuiltinId::SyncOrAndFetch:
        return {.kind = Kind::Or, .after = true};
    case BuiltinId::AtomicXorFetch:
    case BuiltinId::SyncXorAndFetch:
        return {.kind = Kind::Xor, .after = true};
    case BuiltinId::AtomicNandFetch:
    case BuiltinId::SyncNandAndFetch:
        return {.kind = Kind::Nand, .after = true};
    case BuiltinId::AtomicMinFetch:
        return {.kind = Kind::Min, .after = true};
    case BuiltinId::AtomicMaxFetch:
        return {.kind = Kind::Max, .after = true};
    default:
        VBUG("no atomic operation");
    }
}

Value BuiltinCode::atomic_operation(BuiltinId id, const Atomic &object,
                                    Value operand)
{
    using Kind = AtomicOperation::Kind;
    AtomicOperation operation = atomic_operation_of(id);
    Place raw = place(object, object.at);
    /* (a pointer moves by an i64 of bytes) */
    if (object.held != Scalar::Ptr)
        operand = to_bits(object, operand);
    if (operation.kind == Kind::Add || operation.kind == Kind::Sub) {
        if (operation.kind == Kind::Sub)
            operand = narrowed(object, b.negate(operand));
        Value old = b.atomic_add(raw, operand);
        if (operation.after)
            old = narrowed(object, op(Binary::Add, old, operand));
        return from_bits(object, old);
    }
    /* a compare and swap until no other write came between */
    Place seen = place(object, b.slot(object.size, object.size));
    Place result = place(object, b.slot(object.size, object.size));
    b.store(seen, b.atomic_load(raw));
    codegen::gen::Label again = b.label();
    codegen::gen::Label finished = b.label();
    b.branch(again);
    b.place(again);
    Value old = b.load(seen);
    Value made = old;
    switch (operation.kind) {
    case Kind::Or:
        made = op(Binary::Or, old, operand);
        break;
    case Kind::Xor:
        made = op(Binary::Xor, old, operand);
        break;
    case Kind::And:
    case Kind::Nand:
        made = op(Binary::And, old, operand);
        break;
    default: {
        /* the smaller or larger, compared as the object's type */
        Compare order = Compare::Lt;
        if (operation.kind == Kind::Max)
            order = Compare::Gt;
        Value replaces =
            b.compare(order, from_bits(object, operand), from_bits(object, old),
                      codegen::gen::scalar_is_signed(object.held));
        codegen::gen::Label replace = b.label();
        codegen::gen::Label join = b.label();
        b.store(result, old);
        b.branch_if(replaces, replace, join);
        b.place(replace);
        b.store(result, operand);
        b.branch(join);
        b.place(join);
        made = b.load(result);
        break;
    }
    }
    if (operation.kind == Kind::Nand) {
        vir::Type type = codegen::gen::scalar_type(raw.scalar);
        made = narrowed(object, op(Binary::Xor, made, b.integer(type, -1)));
    }
    Value now = b.atomic_compare_exchange(raw, old, made);
    b.store(seen, now);
    b.branch_if(b.compare(Compare::Eq, now, old, false), finished, again);
    b.place(finished);
    if (operation.after)
        return from_bits(object, made);
    return from_bits(object, old);
}

Value BuiltinCode::atomic_compare_exchange(const Atomic &object, Value expected,
                                           Value desired, Value &same)
{
    Value wanted = to_bits(object, expected);
    Value old = b.atomic_compare_exchange(place(object, object.at), wanted,
                                          to_bits(object, desired));
    same = b.compare(Compare::Eq, old, wanted, false);
    return from_bits(object, old);
}

/* (`desired`: an object's address) */
Value BuiltinCode::atomic_compare_exchange_at(const Atomic &object,
                                              Value expected, Value desired)
{
    Place seen = place(object, expected);
    Value wanted = b.load(seen);
    Value old =
        b.atomic_compare_exchange(place(object, object.at), wanted, desired);
    Value same = b.compare(Compare::Eq, old, wanted, false);
    codegen::gen::Label failed = b.label();
    codegen::gen::Label finished = b.label();
    b.branch_if(same, finished, failed);
    b.place(failed);
    b.store(seen, old);
    b.branch(finished);
    b.place(finished);
    return same;
}

Value BuiltinCode::atomic_bits(const Atomic &object, Value v)
{
    return to_bits(object, v);
}

Value BuiltinCode::loaded_bits(const Atomic &object, Value at)
{
    return b.load(place(object, at));
}

void BuiltinCode::atomic_move(BuiltinId id, const Atomic &object, Value first,
                              Value second)
{
    Place raw = place(object, object.at);
    Place operand = place(object, first);
    if (id == BuiltinId::AtomicLoad)
        b.store(operand, b.atomic_load(raw));
    else if (id == BuiltinId::AtomicStore)
        b.atomic_store(raw, b.load(operand));
    else
        b.store(place(object, second), b.atomic_exchange(raw, b.load(operand)));
}

} // namespace cplusplus::sema2

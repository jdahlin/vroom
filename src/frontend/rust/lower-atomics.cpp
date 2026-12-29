/* core's atomic intrinsics.  Each is sequentially consistent, whatever order
   its name asks for: that is no weaker than any of them */
module;

#include <utility>
#include <algorithm>
#include <stdint.h>

module rust;

import :internal;
import :check;
import :lower;

extern "C++" {

namespace rust
{

/* what is stored for `old` by an operation that the machine has not */
Value FunctionLowering::updated(Intrinsic how, Type *t, Value old, Value with)
{
    if (how == Intrinsic::AtomicAnd)
        return combine(Binary::And, old, with);
    if (how == Intrinsic::AtomicOr)
        return combine(Binary::Or, old, with);
    if (how == Intrinsic::AtomicXor)
        return combine(Binary::Xor, old, with);
    if (how == Intrinsic::AtomicNand)
        return combine(Binary::Xor, combine(Binary::And, old, with),
                       b.integer(old.type, -1));
    const Value made = slot_of(t);
    Label larger = b.label(), smaller = b.label(), end = b.label();
    b.branch_if(b.compare(Compare::Gt, old, with, t->is_signed), larger,
                smaller);
    Value kept = old, other = with;
    if (how == Intrinsic::AtomicLesser)
        std::swap(kept, other);
    b.place(larger);
    store(t, made, kept);
    b.branch(end);
    b.place(smaller);
    store(t, made, other);
    b.branch(end);
    b.place(end);
    return load(t, made);
}

/* `with` applied to what is at the place; what was there before */
Value FunctionLowering::update(Intrinsic how, Type *t,
                               const codegen::gen::Place &at, Value with)
{
    const Scalar own = scalar_of(*t);
    const Value seen = slot_of(t);
    store(t, seen, b.convert(b.atomic_load(at), at.scalar, own));
    Label again = b.label(), done = b.label();
    b.place(again);
    const Value old = load(t, seen);
    const Value found =
        b.convert(b.atomic_compare_exchange(
                      at, b.convert(old, own, at.scalar),
                      b.convert(updated(how, t, old, with), own, at.scalar)),
                  at.scalar, own);
    store(t, seen, found);
    b.branch_if(b.compare(Compare::Eq, found, old, false), done, again);
    b.place(done);
    return load(t, seen);
}

/* the unsigned integer of as many bytes: what the machine's atomics are of */
static Scalar atomic_scalar(uint64_t size)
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

Value FunctionLowering::atomic(Type *definition, const Value *arguments,
                               Value into)
{
    const Intrinsic how = definition->function->intrinsic;
    if (how == Intrinsic::AtomicFence) {
        b.fence();
        return {};
    }
    Type *t = definition->arguments[0];
    if (!atomic_fits(*t))
        return anything(program.signature_of(definition).result, into);
    if (t->is_wide()) {
        unit.unsupported(calling, "an atomic operation on 16 bytes");
        return anything(program.signature_of(definition).result, into);
    }
    const Scalar own = scalar_of(*t);
    const Scalar s = atomic_scalar(program.layout_of(t).size);
    const codegen::gen::Place at{.address = arguments[0],
                                 .scalar = s,
                                 .align = codegen::gen::scalar_size(s)};
    if (how == Intrinsic::AtomicLoad)
        return b.convert(b.atomic_load(at), s, own);
    const Value given = b.convert(arguments[1], own, s);
    switch (how) {
    case Intrinsic::AtomicStore:
        b.atomic_store(at, given);
        return {};
    case Intrinsic::AtomicExchange:
        return b.convert(b.atomic_exchange(at, given), s, own);
    case Intrinsic::AtomicAdd:
        return b.convert(b.atomic_add(at, given), s, own);
    case Intrinsic::AtomicSubtract:
        return b.convert(
            b.atomic_add(at,
                         combine(Binary::Sub, b.integer(given.type, 0), given)),
            s, own);
    case Intrinsic::AtomicCompareExchange: {
        /* (what was there, and whether it was what was expected) */
        const Value old = b.atomic_compare_exchange(
            at, given, b.convert(arguments[2], own, s));
        Type *pair = program.signature_of(definition).result;
        if (!into.id)
            into = slot_of(pair);
        store(t, b.offset(into, offset_in(pair, 0, 0)), b.convert(old, s, own));
        store(types.boolean, b.offset(into, offset_in(pair, 0, 1)),
              b.compare(Compare::Eq, old, given, false));
        return into;
    }
    default:
        /* (a pointer's bits are changed with a usize) */
        if (own == Scalar::Ptr)
            return b.convert(update(how, types.usize, at, arguments[1]),
                             scalar_of(*types.usize), own);
        return update(how, t, at, arguments[1]);
    }
}

} // namespace rust

} // extern "C++"

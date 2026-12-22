/*
 * atomic-builtins.cpp: [impl.clang] the signatures of GNU's __atomic_ and
 * __sync_ builtins (GCC's manual, "Built-in Functions for Memory Model
 * Aware Atomic Operations" and "Legacy __sync Built-in Functions"), by the
 * type of the object their first argument points to
 * (builtin-signatures.h).
 */
#include "builtin-signatures.h"

namespace cplusplus::sema2
{

/* the memory order and the weak flag are integers of the call alone */
void BuiltinSignatures::pass_order(uint32_t i)
{
    while (i++ < arguments.size())
        parameters.append(Type::fundamental(FundamentalType::Int));
}

/* the object: one of a type whose value the operation reads and writes, not
   const but where it is only loaded */
Analysed<Type> BuiltinSignatures::atomic_object()
{
    const char *wanted = "a pointer to the atomic object";
    auto object = pointee(0, wanted);
    if (!object)
        return object.failure();
    if (object->is_void() || object->as_function_type() || object->as_array())
        return wrong(0, wanted);
    bool loads = builtin.id == BuiltinId::AtomicLoad ||
                 builtin.id == BuiltinId::AtomicLoadN;
    if (object->is_const() && !loads)
        return wrong(0, "a pointer to a non-const object");
    if (auto of = object->as_class()) {
        if (!object->is_complete())
            return wrong(0, wanted);
        if (of->has_nontrivial_copy() || of->has_nontrivial_destructor())
            return wrong(0, "a pointer to a trivially copyable object");
    }
    parameters.append(context.pointer_to(*object));
    return *object;
}

static bool is_generic(BuiltinId id)
{
    return id == BuiltinId::AtomicLoad || id == BuiltinId::AtomicStore ||
           id == BuiltinId::AtomicExchange ||
           id == BuiltinId::AtomicCompareExchange;
}

static bool moves(BuiltinId id)
{
    return id == BuiltinId::AtomicLoadN || id == BuiltinId::AtomicStoreN ||
           id == BuiltinId::AtomicExchangeN ||
           id == BuiltinId::AtomicCompareExchangeN;
}

static bool adds(BuiltinId id)
{
    return id == BuiltinId::AtomicFetchAdd || id == BuiltinId::AtomicFetchSub ||
           id == BuiltinId::AtomicAddFetch || id == BuiltinId::AtomicSubFetch;
}

Analysed<Type> BuiltinSignatures::atomic()
{
    if (strncmp(builtin.spelling, "__sync_", 7) == 0)
        return sync();
    Type nothing = Type::fundamental(FundamentalType::Void);
    if (builtin.id == BuiltinId::AtomicTestAndSet ||
        builtin.id == BuiltinId::AtomicClear) {
        /* (of a byte, whatever the pointer's type) */
        parameters.append(
            context.pointer_to(nothing.qualified({.volatile_ = true})));
        pass_order(1);
        if (builtin.id == BuiltinId::AtomicClear)
            return nothing;
        return Type::fundamental(FundamentalType::Bool);
    }
    auto object = atomic_object();
    if (!object)
        return object.failure();
    Type held = object->unqualified();
    if (is_generic(builtin.id)) {
        Type out = context.pointer_to(held);
        Type in = context.pointer_to(held.qualified({.const_ = true}));
        switch (builtin.id) {
        case BuiltinId::AtomicLoad:
            parameters.append(out);
            break;
        case BuiltinId::AtomicStore:
            parameters.append(in);
            break;
        case BuiltinId::AtomicExchange:
            parameters.append(in);
            parameters.append(out);
            break;
        default:
            parameters.append(out);
            parameters.append(in);
            parameters.append(Type::fundamental(FundamentalType::Bool));
            pass_order(4);
            return Type::fundamental(FundamentalType::Bool);
        }
        pass_order(parameters.size());
        return nothing;
    }
    const char *wanted = "a pointer to an integer or a pointer";
    bool integer = held.is_integral() || held.is_unscoped_enumeration();
    if (!moves(builtin.id)) {
        /* an operation: of integers but bool, or a pointer moved by bytes */
        if (held.is_floating_point() && adds(builtin.id))
            return not_yet("an atomic operation on a floating-point object");
        bool moved = held.as_pointer() && adds(builtin.id);
        if (!moved &&
            (!integer || held.representation() == FundamentalType::Bool))
            return wrong(0, "a pointer to an integer");
        if (moved)
            parameters.append(Type::fundamental(context.difference_type()));
        else
            parameters.append(held);
        pass_order(2);
        return held;
    }
    if (!integer && !held.as_pointer())
        return wrong(0, wanted);
    switch (builtin.id) {
    case BuiltinId::AtomicLoadN:
        pass_order(1);
        return held;
    case BuiltinId::AtomicStoreN:
        parameters.append(held);
        pass_order(2);
        return nothing;
    case BuiltinId::AtomicExchangeN:
        parameters.append(held);
        pass_order(2);
        return held;
    default:
        parameters.append(context.pointer_to(held));
        parameters.append(held);
        parameters.append(Type::fundamental(FundamentalType::Bool));
        pass_order(4);
        return Type::fundamental(FundamentalType::Bool);
    }
}

/* the __sync_ ones: every operand of the object's type; more arguments
   (GCC: the objects protected) say nothing */
Analysed<Type> BuiltinSignatures::sync()
{
    auto object = atomic_object();
    if (!object)
        return object.failure();
    Type held = object->unqualified();
    if (!held.is_integral() && !held.is_unscoped_enumeration() &&
        !held.as_pointer())
        return wrong(0, "a pointer to an integer or a pointer");
    switch (builtin.id) {
    case BuiltinId::SyncLockRelease:
        return Type::fundamental(FundamentalType::Void);
    case BuiltinId::SyncValCompareAndSwap:
        parameters.append(held);
        parameters.append(held);
        return held;
    case BuiltinId::SyncBoolCompareAndSwap:
        parameters.append(held);
        parameters.append(held);
        return Type::fundamental(FundamentalType::Bool);
    case BuiltinId::SyncSwap:
    case BuiltinId::SyncLockTestAndSet:
        parameters.append(held);
        return held;
    default:
        if (held.as_pointer() || held.representation() == FundamentalType::Bool)
            return not_yet("a __sync_ operation on this type");
        parameters.append(held);
        return held;
    }
}

} // namespace cplusplus::sema2

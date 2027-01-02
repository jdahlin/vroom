/*
 * atomic-code.h: atomic objects for every front end: a whole object read, written, exchanged, and computed with
 * (gen/atomic-code.cpp).  Its value is that of its type in a slot of the object's size, whose bytes are compared and
 * exchanged: by an instruction where the object is of 1, 2, 4 or 8 bytes and aligned to them, else by libatomic.
 *
 * A load, a store and a call of libatomic have the memory order that is asked for; every other operation is
 * sequentially consistent, which is stronger than any.
 */
#ifndef VCC_CODEGEN_ATOMIC_CODE_H
#define VCC_CODEGEN_ATOMIC_CODE_H

#include <cstdint>
#include <optional>

/* (read before gen.h imports vir, which has it too) */
#include "common/span.h"

#include "codegen/wide-values.h"

namespace codegen::gen
{

/* the unsigned integer of `size` bytes an instruction compares and exchanges */
Scalar atomic_bits(uint32_t size);

/* the memory order of a call: a constant, one of the __ATOMIC_ macros, or an int computed */
struct AtomicOrder {
    std::optional<int64_t> known;
    Value value;
};

/* an atomic object: its bytes, and whether an instruction operates on them */
struct AtomicAccess {
    Value address;
    uint64_t size = 4;
    uint32_t align = 4;
    bool lock_free = true;
    bool is_volatile = false;
    /* [impl.clang]: a builtin's, which calls libatomic's functions of the object's size; a written access calls the
       generic ones */
    bool sized = false;
    MemoryOrder order = MemoryOrder::SequentiallyConsistent;
    /* the orders that libatomic is given, as they are written; none: sequentially consistent */
    std::optional<AtomicOrder> asked, asked_on_failure;
};
/* `align`: what is known of the address */
AtomicAccess atomic_access(Value address, uint64_t size, uint32_t align,
                           bool is_volatile);

struct AtomicOperation {
    enum class Kind : uint8_t { Add, Sub, And, Or, Xor, Nand, Min, Max };
    Kind kind = Kind::Add;
    /* the value after the operation, not the one before it */
    bool after = false;
};

/* the type of an atomic object's value: a scalar, a number of a wide kind, or an object */
struct AtomicValue {
    std::optional<Scalar> scalar;
    WideKind wide = WideKind::None;
    uint64_t size = 4;
    uint32_t align = 4;
};

/* what a function's target and level say of its atomics */
struct AtomicTarget {
    vir::Target target = vir::Target::X8664linux;
    bool is_optimized = false;
    /* WebAssembly's and, or and exchange-or of its threads proposal */
    bool has_wasm_atomics = false;
};

class AtomicCode
{
  public:
    AtomicCode(FunctionBuilder &builder, const PassingRules &passing_rules,
               AtomicTarget its_target)
        : b(builder), rules(passing_rules), target(its_target)
    {
    }

    /* ---- objects ---- */
    /* a slot of the object's size, zero: the bytes of the padding compare equal */
    Value slot(const AtomicAccess &object);
    /* ... that holds `value`, of its type: a scalar, or the address of an object */
    Value slot_of(const AtomicAccess &object, const AtomicValue &type,
                  Value value);
    /* the value in the slot `from`: a scalar's read, another's copied into `into`, or into a new object */
    Value value_in(const AtomicValue &type, Value from, uint32_t align,
                   std::optional<Value> into);

    /* ---- operations on the whole object; the other operand is in a slot ---- */
    void load(const AtomicAccess &object, Value to);
    void store(const AtomicAccess &object, Value from);
    void load(AtomicAccess object, Value to, const AtomicOrder &order);
    void store(AtomicAccess object, Value from, const AtomicOrder &order);
    /* what was there into the slot `to` */
    void exchange(const AtomicAccess &object, Value from, Value to);
    /* whether the object held `expected`'s bytes and now holds `desired`'s; what it held is left in `expected`, which
       may be written though the exchange succeeds: a slot of the caller's own */
    Value compare_exchange(const AtomicAccess &object, Value expected,
                           Value desired);
    /* __atomic_compare_exchange: `expected` is an object of the value's type, which others may read: written by a
       failed exchange alone */
    Value exchange_expected(const AtomicAccess &object, const AtomicValue &type,
                            Value expected, Value desired);
    /* `delta`, an integer of atomic_bits(), added to one; what was there */
    Value add(const AtomicAccess &object, Value delta);

    /* ---- read, computed with and written ---- */
    /* `operand` is a scalar of `passed`, or an object of the type; of a pointer, it is a number of bytes */
    Value fetch(const AtomicOperation &operation, const AtomicAccess &object,
                const AtomicValue &type, Value operand, Scalar passed,
                std::optional<Value> into);
    /* `kind` of the __int128 object and the one at `operand` by libatomic's own function, what was there into `old`;
       false: it has none */
    bool fetch_sixteen(AtomicOperation::Kind kind, const AtomicAccess &object,
                       Value operand, Value old);
    /* __atomic_test_and_set and __atomic_clear of the byte at `address` */
    Value test_and_set(Value address);
    void clear(Value address, const AtomicOrder &order);

    /* an integer of a pointer's bits as the pointer */
    Value to_pointer(Value bits);

  private:
    /* a branch on an order that is not known: the weaker instruction's path, then the other's, which join */
    struct Paths {
        Label weak, strong, joined;
    };
    Paths ordered(Compare is_weak, const AtomicOrder &order, int64_t than);
    Value call_sixteen(Runtime function, WideOperands given,
                       std::optional<Value> out, std::optional<Scalar> result);
    Value call(Runtime function, common::VspanRange<const Value> given,
               std::optional<Scalar> result);
    Value order_of(const std::optional<AtomicOrder> &asked);
    WideOperand order_operand(const std::optional<AtomicOrder> &asked)
    {
        return {.value = order_of(asked), .scalar = Scalar::I32};
    }
    Value size_of(const AtomicAccess &object);
    Value truncated(Value v, Scalar held);
    Value combined(AtomicOperation::Kind kind, Value old, Value operand,
                   Scalar held);
    void combined_words(AtomicOperation::Kind kind, Value old, Value operand,
                        Value made, bool is_signed);
    void combined_floats(AtomicOperation::Kind kind, WideKind of, Value old,
                         Value operand, Value made);
    void choose(Value replaces, Value made, Value old, Value operand,
                uint32_t bytes);
    Value fetch_wide(const AtomicOperation &operation,
                     const AtomicAccess &object, const AtomicValue &type,
                     Value operand, std::optional<Value> into);
    bool is_arm64() const
    {
        return target.target == vir::Target::A64Linux ||
               target.target == vir::Target::A64Darwin ||
               target.target == vir::Target::A64Windows;
    }
    WideValues wide()
    {
        return {b, rules};
    }

    FunctionBuilder &b;
    PassingRules rules;
    AtomicTarget target;
};

} // namespace codegen::gen

#endif

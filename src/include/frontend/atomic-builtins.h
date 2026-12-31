/*
 * atomic-builtins.h: what an atomic builtin (__atomic_, __c11_atomic_,
 * __sync_) does with its object, said once for both front ends: the types it
 * takes and the memory orders that mean something.  The front ends have
 * numbers of their own for the builtins, so the name is the key.
 */
#ifndef VCC_FRONTEND_ATOMIC_BUILTINS_H
#define VCC_FRONTEND_ATOMIC_BUILTINS_H
#include <stdint.h>
#include <string_view>

namespace frontend
{

enum class AtomicFamily : uint8_t { Gnu, C11, Sync };

/* the values an operation takes */
enum class AtomicOperands : uint8_t {
    Byte,       /* test_and_set and clear: whatever the pointer's type */
    Movable,    /* read, written, exchanged: any C11 object */
    Addable,    /* integers, pointers and floating-point numbers */
    Comparable, /* integers and floating-point numbers */
    Integer,
};

/* which orders it can have; Compare: its last argument is the failure's */
enum class AtomicOrders : uint8_t { Any, Load, Store, Compare };

struct AtomicOperation {
    AtomicFamily family;
    AtomicOperands operands;
    AtomicOrders orders;
    bool is_generic; /* GNU's forms whose values are behind pointers */
};

constexpr AtomicOperation atomic_operation(std::string_view name)
{
    AtomicOperation is = {.family = AtomicFamily::Gnu,
                          .operands = AtomicOperands::Integer,
                          .orders = AtomicOrders::Any,
                          .is_generic = false};
    if (name.starts_with("__sync_")) {
        is.family = AtomicFamily::Sync;
        return is;
    }
    if (name.starts_with("__c11_")) {
        is.family = AtomicFamily::C11;
        name.remove_prefix(4);
    }
    name.remove_prefix(std::string_view("__atomic_").size());
    if (name.starts_with("load"))
        is.orders = AtomicOrders::Load;
    else if (name.starts_with("store") || name == "clear")
        is.orders = AtomicOrders::Store;
    else if (name.starts_with("compare_exchange"))
        is.orders = AtomicOrders::Compare;
    if (name == "test_and_set" || name == "clear") {
        is.operands = AtomicOperands::Byte;
    } else if (is.orders != AtomicOrders::Any || name == "init" ||
               name.starts_with("exchange")) {
        is.operands = AtomicOperands::Movable;
        is.is_generic = is.family == AtomicFamily::Gnu && !name.ends_with("_n");
    } else if (name.contains("add") || name.contains("sub")) {
        is.operands = AtomicOperands::Addable;
    } else if (name.contains("min") || name.contains("max")) {
        is.operands = AtomicOperands::Comparable;
    }
    return is;
}

/* whether it takes a value of a type that is one of these, or none: a
   floating-point type is one the targets have operations for, not x87's */
constexpr bool atomic_takes(AtomicOperation is, bool integer, bool pointer,
                            bool floating)
{
    switch (is.operands) {
    case AtomicOperands::Byte:
        return true;
    case AtomicOperands::Movable:
        return is.family == AtomicFamily::C11 || integer || pointer || floating;
    case AtomicOperands::Addable:
        return integer || pointer || floating;
    case AtomicOperands::Comparable:
        return integer || floating;
    case AtomicOperands::Integer:
        break;
    }
    return integer;
}

/* ... as clang names them */
constexpr const char *atomic_operand_kinds(AtomicOperation is)
{
    if (is.operands == AtomicOperands::Integer)
        return "integer";
    if (is.operands == AtomicOperands::Comparable)
        return "integer or supported floating point type";
    return "integer, pointer or supported floating point type";
}

/* [support.atomic], [C23 7.17.3]: clang's warning (-Watomic-memory-ordering)
   of the constant `order`, 0 (relaxed) to 5 (seq_cst), as argument `at` of
   `count`; 0: it is fine */
constexpr const char *atomic_order_fault(AtomicOperation is, uint32_t at,
                                         uint32_t count, uint64_t order)
{
    const bool failure = is.orders == AtomicOrders::Compare && at + 1 == count;
    bool valid = order <= 5;
    if (is.orders == AtomicOrders::Load || failure)
        valid = valid && order != 3 && order != 4;
    if (is.orders == AtomicOrders::Store)
        valid = order == 0 || order == 3 || order == 5;
    if (valid)
        return {};
    if (failure)
        return "failure memory order argument to atomic operation is invalid";
    if (is.orders == AtomicOrders::Compare)
        return "success memory order argument to atomic operation is invalid";
    return "memory order argument to atomic operation is invalid";
}

} // namespace frontend

#endif

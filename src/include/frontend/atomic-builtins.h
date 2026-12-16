/* What an atomic builtin does, by spelling: the facts of atomic-builtins.def
   that do not depend on a front end. */
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string.h>

namespace frontend
{

enum class AtomicOperation : uint8_t {
    Load,
    LoadInto, /* GNU's generic forms: the values through pointers */
    Store,
    StoreFrom,
    Exchange,
    ExchangeThrough,
    CompareExchange,
    CompareExchangeThrough,
    Add,
    Sub,
    And,
    Or,
    Xor,
    Nand,
    Max,
    Min,
    UnsignedMax,
    UnsignedMin,
    ValueCompareSwap,
    BoolCompareSwap,
    LockRelease,
    TestAndSet,
    Clear,
    Init,
    ThreadFence,
    SignalFence,
    LockFree,
};

struct AtomicBuiltin {
    const char *name;
    AtomicOperation operation;
    bool after;
};

inline constexpr auto atomic_builtins = std::to_array<AtomicBuiltin>({
// NOLINTNEXTLINE(cppcoreguidelines-macro-usage): the rows of a .def
#define ATOMIC_BUILTIN(name_, id_, flags_, sig_, operation_, after_)           \
    {.name = name_, .operation = AtomicOperation::operation_, .after = after_},
#include "frontend/atomic-builtins.def"
#undef ATOMIC_BUILTIN
});

/* the row of a spelling of length bytes; nullptr: none */
inline const AtomicBuiltin *atomic_builtin_find(const char *name, size_t length)
{
    for (const AtomicBuiltin &row : atomic_builtins)
        if (strlen(row.name) == length && !memcmp(row.name, name, length))
            return &row;
    return nullptr;
}

} // namespace frontend

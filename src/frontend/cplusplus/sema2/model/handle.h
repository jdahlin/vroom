/*
 * handle.h: what every class of sema2's model is underneath
 * (doc/PLAN-sema2.md): a handle on a record of storage.  No virtual
 * dispatch, no RTTI, no heap: a derived class (Function from Declaration,
 * later Method from Function) is the same handle with more questions.
 */
#pragma once

#include <stdint.h>

#include "frontend/cplusplus/optional.h"

namespace cplusplus::sema2
{

struct Storage;

/* in a derived class: Optional<Class> may make the empty state it never
   hands out */
// NOLINTNEXTLINE(cppcoreguidelines-macro-usage): it writes access specifiers
#define SEMA2_HANDLE_OPTIONAL(Class)                                           \
  protected:                                                                   \
    template <typename T> friend class cplusplus::Optional;                    \
    Class() = default;                                                         \
                                                                               \
  public:

class Handle
{
  public:
    /* the storage record: for storage and the context, never a rule */
    uint32_t index() const
    {
        return slot;
    }
    friend bool operator==(Handle a, Handle b)
    {
        return a.home == b.home && a.slot == b.slot;
    }

  protected:
    /* (Optional's empty state alone: see SEMA2_HANDLE_OPTIONAL) */
    Handle() = default;
    Handle(const Storage &storage, uint32_t record)
        : home(&storage), slot(record)
    {
    }
    /* the storage the record is in, and the record */
    const Storage *home{};
    uint32_t slot = 0;
};

} // namespace cplusplus::sema2

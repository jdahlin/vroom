/*
 * handle.h: what every class of sema2's model is underneath
 * (doc/PLAN-sema2.md): a handle on a record of storage.  No virtual
 * dispatch, no RTTI, no heap: a derived class (Function from Declaration,
 * later Method from Function) is the same handle with more questions.
 */
#pragma once

#include <stdint.h>

#include "index.h"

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

template <typename I> class Handle
{
  public:
    /* the storage record: for storage and the context, never a rule */
    I index() const
    {
        return slot;
    }
    /* (its record is in `storage`: the context's mutations check their
       handle's owner with it) */
    bool stored_in(const Storage &storage) const
    {
        return home == &storage;
    }
    friend bool operator==(Handle a, Handle b)
    {
        return a.home == b.home && a.slot == b.slot;
    }

  protected:
    /* (a class type binds its declaration's storage) */
    friend class Type;
    /* (a lookup's walk reads its first declaration's storage) */
    friend class LookupResult;
    friend class LookupEntry;
    /* (Optional's empty state alone: see SEMA2_HANDLE_OPTIONAL) */
    Handle() = default;
    Handle(const Storage &storage, I record) : home(&storage), slot(record)
    {
    }
    /* the storage the record is in, and the record */
    const Storage *home{};
    I slot;
};

} // namespace cplusplus::sema2

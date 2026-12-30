/*
 * handle.h: what every class of sema's model is underneath
 * (doc/PLAN-sema.md): a handle on a record of storage.  No virtual
 * dispatch, no RTTI, no heap: a derived class (Function from Declaration,
 * later Method from Function) is the same handle with more questions.
 */
#pragma once

#include "index.h"

namespace cplusplus::sema
{

struct Storage;

/* in a derived class: Optional<Class> may make the empty state it never
   hands out */
// NOLINTNEXTLINE(cppcoreguidelines-macro-usage): it writes access specifiers
#define SEMA_HANDLE_OPTIONAL(Class)                                            \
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
    /* (a class type binds its declaration's storage, a lookup's walk reads
       its first declaration's.  Not friends of this class: cl reads a
       friend with the class, and both hold a Declaration) */
    const Storage *record_storage() const
    {
        return home;
    }
    friend bool operator==(Handle a, Handle b)
    {
        return a.home == b.home && a.slot == b.slot;
    }

    /* (HasOwnNone: a handle on no storage) */
    using OwnNone = void;

  protected:
    /* (Optional's empty state alone: see SEMA_HANDLE_OPTIONAL) */
    Handle() = default;
    Handle(const Storage &storage, I record) : home(&storage), slot(record)
    {
    }
    /* the storage the record is in, and the record */
    const Storage *home{};
    I slot;

  private:
    template <typename T> friend class cplusplus::Optional;
    bool is_none() const
    {
        return !home;
    }
    void become_none(uint32_t number)
    {
        home = {};
        slot.number = number;
    }
    uint32_t none_number() const
    {
        return slot.number;
    }
};

} // namespace cplusplus::sema

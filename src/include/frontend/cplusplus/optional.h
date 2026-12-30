#ifndef VCC_CPLUSPLUS_OPTIONAL_H
#define VCC_CPLUSPLUS_OPTIONAL_H

/*
 * optional<T>: a T or none, without the C++ library (CPLUSPLUS_FLAGS has
 * -nostdinc++).  Three shapes:
 *
 *   optional<T>                any trivially copyable T: the value and a flag
 *   optional<table_index<Tag>> the index alone, 4 bytes: none is the index
 *                              index_none<Tag>::value (0 unless a table says
 *                              otherwise, as scope_index's UINT32_MAX)
 *   optional<T &>              one pointer, none is null
 *
 * value() of none is a bug; the ASan build checks it (VBUG), as
 * owned_array's subscript.  value_or() and the explicit bool are the ways
 * to read one that may be none.
 */

#include <type_traits>
#include "common/asan.h"
#include "common/fail.h"
#include "frontend/cplusplus/table-index.h"

namespace cplusplus
{

/* none, as a value of its own: optional<T> o = none_value; */
struct NoneT {
    explicit constexpr NoneT(int)
    {
    }
};
inline constexpr NoneT none_value{0};

inline constexpr void check_present(bool present)
{
    if (!present) [[unlikely]]
        VBUG("value() of an optional that is none");
}

/* the index a table's optional reads as none; a table whose record 0 is a
   real record specialises it */
template <typename Tag> struct IndexNone {
    static constexpr uint32_t value = 0;
};

template <typename T> class Optional
{
    static_assert(std::is_trivially_copyable_v<T> &&
                      std::is_trivially_destructible_v<T>,
                  "optional holds trivially copyable values");

  public:
    constexpr Optional() = default;
    constexpr Optional(NoneT)
    {
    }
    constexpr Optional(const T &v) : stored(v), present(true)
    {
    }
    explicit constexpr operator bool() const
    {
        return present;
    }
    constexpr bool has_value() const
    {
        return present;
    }
    /* OPTIMIZATION: a named optional's value is read where it is when two
       registers do not hold it: some of the analysis's results are 800
       bytes, and *result is passed on by reference.  A temporary's value is
       a value */
    using Read =
        std::conditional_t<(sizeof(T) > 2 * sizeof(void *)), const T &, T>;
    constexpr Read value() const &
    {
        check_present(present);
        return stored;
    }
    constexpr T value() const &&
    {
        check_present(present);
        return stored;
    }
    constexpr Read operator*() const &
    {
        return value();
    }
    constexpr T operator*() const &&
    {
        check_present(present);
        return stored;
    }
    /* the value, changed where it is: for one too large to copy */
    constexpr T &in_place()
    {
        check_present(present);
        return stored;
    }
    constexpr T value_or(T otherwise) const
    {
        if (present)
            return stored;
        return otherwise;
    }
    constexpr const T *operator->() const
    {
        check_present(present);
        return &stored;
    }
    friend constexpr bool operator==(Optional a, Optional b)
    {
        if (a.present != b.present)
            return false;
        if (!a.present)
            return true;
        return a.stored == b.stored;
    }

  private:
    T stored{};
    bool present = false;
};

template <typename Tag> class Optional<TableIndex<Tag>>
{
    using IndexType = TableIndex<Tag>;
    static constexpr uint32_t none = IndexNone<Tag>::value;

  public:
    constexpr Optional() = default;
    constexpr Optional(NoneT)
    {
    }
    constexpr Optional(IndexType v) : stored(v)
    {
    }
    explicit constexpr operator bool() const
    {
        return stored.index() != none;
    }
    constexpr bool has_value() const
    {
        return stored.index() != none;
    }
    constexpr IndexType value() const
    {
        check_present(has_value());
        return stored;
    }
    constexpr IndexType operator*() const
    {
        return value();
    }
    constexpr IndexType value_or(IndexType otherwise) const
    {
        if (has_value())
            return stored;
        return otherwise;
    }
    friend constexpr bool operator==(Optional, Optional) = default;

  private:
    IndexType stored{none};
};

/* a type whose value-initialized value means none, so that its optional needs
   no flag of its own */
template <typename T> inline constexpr bool zero_is_none = false;

template <typename T>
    requires zero_is_none<T>
class Optional<T>
{
  public:
    constexpr Optional() = default;
    constexpr Optional(NoneT)
    {
    }
    Optional(T v) : stored(v)
    {
    }
    explicit operator bool() const
    {
        return static_cast<bool>(stored.index());
    }
    bool has_value() const
    {
        return static_cast<bool>(stored.index());
    }
    T value() const
    {
        check_present(has_value());
        return stored;
    }
    T operator*() const
    {
        return value();
    }
    T value_or(T otherwise) const
    {
        if (has_value())
            return stored;
        return otherwise;
    }
    const T *operator->() const
    {
        check_present(has_value());
        return &stored;
    }
    friend bool operator==(Optional a, Optional b)
    {
        return a.stored.index() == b.stored.index();
    }

  private:
    T stored{};
};

/* a type with a state of its own that is no value, which only Optional makes
   and asks for: become_none, is_none.  A number of the owner's goes with it
   (sema's Analysed: why there is no value).
   OPTIMIZATION: sema's handles have it, so that an optional one is two words
   and is passed and returned in registers */
template <typename T>
concept HasOwnNone = requires { typename T::OwnNone; };

template <HasOwnNone T> class Optional<T>
{
  public:
    constexpr Optional()
    {
        stored.become_none(0);
    }
    constexpr Optional(NoneT) : Optional()
    {
    }
    constexpr Optional(const T &v) : stored(v)
    {
    }
    static constexpr Optional none_with(uint32_t number)
    {
        Optional made;
        made.stored.become_none(number);
        return made;
    }
    constexpr uint32_t none_number() const
    {
        return stored.none_number();
    }
    explicit constexpr operator bool() const
    {
        return !stored.is_none();
    }
    constexpr bool has_value() const
    {
        return !stored.is_none();
    }
    constexpr T value() const
    {
        check_present(has_value());
        return stored;
    }
    constexpr T operator*() const
    {
        return value();
    }
    constexpr T value_or(T otherwise) const
    {
        if (has_value())
            return stored;
        return otherwise;
    }
    constexpr const T *operator->() const
    {
        check_present(has_value());
        return &stored;
    }
    friend constexpr bool operator==(Optional a, Optional b)
    {
        if (a.has_value() != b.has_value())
            return false;
        return !a.has_value() || a.stored == b.stored;
    }

  private:
    T stored;
};

template <typename T> class Optional<T &>
{
  public:
    constexpr Optional() = default;
    constexpr Optional(NoneT)
    {
    }
    constexpr Optional(T &v) : stored(&v)
    {
    }
    explicit constexpr operator bool() const
    {
        return stored != nullptr;
    }
    constexpr bool has_value() const
    {
        return stored != nullptr;
    }
    constexpr T &value() const
    {
        check_present(stored != nullptr);
        return *stored;
    }
    constexpr T &value_or(T &otherwise) const
    {
        if (stored != nullptr)
            return *stored;
        return otherwise;
    }
    /* -> and * stand where a pointer was read: checked in an ASan build,
       as owned.h's subscripts, and in the others a none faults as the
       pointer did (value() is checked in every build) */
    constexpr T *operator->() const
    {
        if constexpr (VCC_ASAN)
            check_present(stored != nullptr);
        return stored;
    }
    constexpr T &operator*() const
    {
        return *operator->();
    }
    /* the same object, or both none */
    friend constexpr bool operator==(Optional, Optional) = default;

  private:
    T *stored = nullptr;
};

/* the shapes keep their sizes: an index stays 4 bytes, a reference one
   pointer */
static_assert(sizeof(Optional<TableIndex<struct OptionalSizeTag>>) == 4);
static_assert(sizeof(Optional<int &>) == sizeof(int *));

} // namespace cplusplus

#endif

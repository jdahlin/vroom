/*
 * vector.h: the growable array, std::vector's names and interface as far as we
 * use it (vtest --check arrays: nothing else grows an array).
 *
 * What differs from the standard library's: the elements are trivially
 * copyable, moved by realloc or memcpy and never destroyed; there are fewer
 * than 2^32; an index may be any integer; copying a vector copies the handle;
 * reserve() leaves room to grow as push_back() does (doubling from 8); an
 * allocation that fails ends the job (fail.h), so it must not in a scope that
 * holds a scoped resource (scoped-cleanup.h).  Of its own it has extend() and
 * resize_for_overwrite(), whose new elements the caller sets, and release().
 *
 * Zero bytes are an empty vector, so one may be in a structure that is cleared
 * with memset, and it has no destructor: release() gives the memory back.  One
 * that does so at the end of its scope is an Owned<vector<T>>.  The memory is
 * malloc's, or that of a module's allocator over its region (allocator.h).
 */
#ifndef VCC_COMMON_VECTOR_H
#define VCC_COMMON_VECTOR_H

#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include <algorithm>
#include <concepts>
#include <type_traits>

#include "common/allocator.h"
#include "common/asan.h"
#include "common/attributes.h"
#include "common/fail.h"
#include "common/checked-arithmetic.h"

namespace common
{

/* the next capacity (8, then doubling) that holds `need` elements of `size` bytes, or 0 when the byte count overflows */
inline size_t vector_capacity(size_t cap, size_t need, size_t size)
{
    size_t bytes = 0;

    cap = std::max<size_t>(cap, 8);
    while (cap < need) {
        if (cap > SIZE_MAX / 2)
            return 0;
        cap *= 2;
    }
    if (!common::checked_multiply(cap, size, &bytes))
        return 0;
    return cap;
}

template <typename T, typename Allocator = HeapAllocator> class vector
{
  public:
    using value_type = T;
    using size_type = uint32_t;
    using allocator_type = Allocator;
    using iterator = T *;
    using const_iterator = const T *;

    vector() = default;
    explicit vector(Allocator from) : memory(from)
    {
    }

    uint32_t size() const
    {
        return count;
    }
    bool empty() const
    {
        return !count;
    }
    uint32_t capacity() const
    {
        return room;
    }
    T *data()
    {
        return elements;
    }
    const T *data() const
    {
        return elements;
    }
    T *begin()
    {
        return elements;
    }
    T *end()
    {
        return elements + count;
    }
    const T *begin() const
    {
        return elements;
    }
    const T *end() const
    {
        return elements + count;
    }
    /* (checked in an ASan build, as front() and back()) */
    template <std::integral Index> T &operator[](Index i)
    {
        check(static_cast<size_t>(i));
        return elements[i];
    }
    template <std::integral Index> const T &operator[](Index i) const
    {
        check(static_cast<size_t>(i));
        return elements[i];
    }
    T &front()
    {
        return (*this)[0];
    }
    const T &front() const
    {
        return (*this)[0];
    }
    T &back()
    {
        return (*this)[size_t{count} - 1];
    }
    const T &back() const
    {
        return (*this)[size_t{count} - 1];
    }

    /* (value may be an element of this vector) */
    void push_back(const T &value)
    {
        T copy = value;
        if (count == room) [[unlikely]]
            grow(size_t{count} + 1);
        elements[count++] = copy;
    }
    template <typename... Arguments> T &emplace_back(Arguments &&...arguments)
    {
        push_back(T{static_cast<Arguments &&>(arguments)...});
        return back();
    }
    void pop_back()
    {
        check(0);
        count--;
    }
    /* the elements of a range that is not of this vector; only begin() and end() are asked of it, and in MSVC's
       library an iterator is no pointer */
    template <typename Range> void append_range(const Range &range)
    {
        auto n = static_cast<size_t>(range.end() - range.begin());
        /* (an iterator of MSVC's string_view is no pointer) */
        if (n)
            memcpy(static_cast<void *>(extend(n)), &*range.begin(),
                   n * sizeof(T));
    }
    /* value before the element at `at`; it may not be an element of this vector */
    iterator insert(const_iterator at, const T &value)
    {
        auto index = static_cast<size_t>(at - elements);
        extend(1);
        T *place = elements + index;
        memmove(static_cast<void *>(place + 1), place,
                (count - 1 - index) * sizeof(T));
        *place = value;
        return place;
    }
    /* the element that follows the removed one */
    iterator erase(const_iterator at)
    {
        auto index = static_cast<size_t>(at - elements);
        check(index);
        T *place = elements + index;
        count--;
        memmove(static_cast<void *>(place), place + 1,
                (count - index) * sizeof(T));
        return place;
    }
    iterator erase(const_iterator from, const_iterator to)
    {
        auto index = static_cast<size_t>(from - elements);
        auto n = static_cast<size_t>(to - from);
        if (index > count || n > count - index)
            VBUG("a vector's erase outside it");
        T *place = elements + index;
        count -= static_cast<uint32_t>(n);
        if (n)
            memmove(static_cast<void *>(place), place + n,
                    (count - index) * sizeof(T));
        return place;
    }
    /* n elements more, their bytes not set: the first */
    T *extend(size_t n)
    {
        reserve(size_t{count} + n);
        T *first = elements + count;
        count += static_cast<uint32_t>(n);
        return first;
    }
    /* n elements: the first ones kept, new ones `value` */
    void resize(size_t n, const T &value = T{})
    {
        T copy = value;
        reserve(n);
        for (size_t i = count; i < n; i++)
            elements[i] = copy;
        count = static_cast<uint32_t>(n);
    }
    /* n elements: the first ones kept, the bytes of new ones not set */
    void resize_for_overwrite(size_t n)
    {
        reserve(n);
        count = static_cast<uint32_t>(n);
    }
    void assign(size_t n, const T &value)
    {
        T copy = value;
        clear();
        resize(n, copy);
    }
    /* room for n elements in all */
    void reserve(size_t n)
    {
        if (n > room) [[unlikely]]
            grow(n);
    }
    /* no more room than for the elements, which may move: of an array that is
       kept and grows no more */
    void shrink_to_fit()
        requires requires(Allocator &from) { from.reallocate(nullptr, 1); }
    {
        if (!count) {
            release();
        } else if (count < room) {
            elements = static_cast<T *>(memory.reallocate(
                static_cast<void *>(elements), count * sizeof(T)));
            room = count;
        }
    }
    void clear()
    {
        count = 0;
    }
    void release()
    {
        memory_release(memory, elements, room);
        elements = nullptr;
        count = room = 0;
    }

  private:
    void check(size_t i) const
    {
        if constexpr (VCC_ASAN)
            if (i >= count)
                VBUG("index out of a vector's bounds");
    }
    [[gnu::noinline]] void grow(size_t n)
    {
        static_assert(std::is_trivially_copyable_v<T>);
        if constexpr (requires { Allocator::alignment; })
            static_assert(alignof(T) <= Allocator::alignment);
        size_t wanted = common::vector_capacity(room, n, sizeof(T));
        if (!wanted || wanted > UINT32_MAX)
            common::out_of_memory();
        if constexpr (requires { memory.reallocate(elements, n); }) {
            elements = static_cast<T *>(memory.reallocate(
                static_cast<void *>(elements), wanted * sizeof(T)));
        } else {
            void *moved = memory.allocate(wanted * sizeof(T));
            if (count && moved != elements)
                memcpy(moved, static_cast<const void *>(elements),
                       count * sizeof(T));
            memory_release(memory, elements, room);
            elements = static_cast<T *>(moved);
        }
        room = static_cast<uint32_t>(wanted);
    }

    VNO_UNIQUE_ADDRESS Allocator memory{};
    T *elements = nullptr;
    uint32_t count = 0;
    uint32_t room = 0;
};
static_assert(sizeof(vector<int>) == 16);

/* the elements equal to `value` taken out, the others in their order: how many */
template <typename T, typename Allocator>
uint32_t erase(vector<T, Allocator> &from, const T &value)
{
    T gone = value;
    uint32_t kept = 0;
    for (const T &element : from)
        if (!(element == gone))
            from[kept++] = element;
    uint32_t erased = from.size() - kept;
    from.resize(kept);
    return erased;
}

} // namespace common
#endif

/*
 * Growable arrays, in two forms.
 *
 * Over three lvalues: the array pointer `v`, its count `n` and its capacity
 * `cap` (unsigned integers of any width, usually fields of one struct):
 *
 *   VVECTOR_NEED(v, n, cap, k)       room for k more elements
 *   VVECTOR_APPEND(v, n, cap, x)     v[n++] = x, growing first if needed
 *
 * The heap forms grow with realloc: the capacity starts at 8 and doubles,
 * and a request that does not fit the type of `cap` (or in memory) fails the
 * job through vout_of_memory (common/fail.h), so they never return on failure.
 * They must not run in a scope that holds a scoped resource (common/scoped-cleanup.h)
 * (scoped-cleanup.h).  `v` is NULL while `cap` is 0.
 *
 *   VVECTOR_NEED_IN(alloc, v, n, cap, k), VVECTOR_APPEND_IN(alloc, v, n, cap, x)
 *     the same over memory from alloc(bytes) (a region or per-thread arena:
 *     it must not return NULL); the old array is copied and never freed.
 *
 * VVECTOR(T) is the usual struct { T *v; uint32_t n, cap; } to declare a
 * vector with these macros: VVECTOR_APPEND(a.v, a.n, a.cap, x).
 *
 * VVEC and VVEC_PUSH are the older arena-only form the linker uses; its pass
 * moves to the macros above.  Arguments are evaluated more than once: pass
 * lvalues without side effects.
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
#include "common/fail.h"
#include "common/checked-arithmetic.h"

namespace common
{

/* the next capacity (8, then doubling) that holds `need` elements of `size` bytes, or 0 when the byte count overflows */
static inline size_t vector_capacity(size_t cap, size_t need, size_t size)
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

/* p (realloc'ed) holding at least `need` elements of `size` bytes, *cap updated: VVECTOR_NEED as a
   function, for arrays reused from one job to the next (the lowerings' per-function tables) */
static inline void *vector_reserve(void *p, uint32_t *cap, size_t need,
                                   size_t size)
{
    size_t c = 0;

    if (need <= *cap)
        return p;
    c = common::vector_capacity(*cap, need, size);
    if (!c || c > UINT32_MAX || !(p = realloc(p, c * size)))
        common::out_of_memory();
    *cap = static_cast<uint32_t>(c);
    return p;
}

/* does `cap` (any unsigned type: the macro passes its own width as `max`) hold the capacity */
#define VVECTOR_CAPACITY_(cap, newcap)                                         \
    ((size_t)(decltype(cap))(newcap) == (newcap))

#define VVECTOR_NEED(v, n, cap, k)                                             \
    do {                                                                       \
        size_t vv_need_ = (size_t)(n) + (size_t)(k);                           \
        if (vv_need_ < (size_t)(n))                                            \
            common::out_of_memory();                                           \
        if (vv_need_ > (size_t)(cap)) {                                        \
            size_t vv_cap_ = common::vector_capacity((size_t)(cap), vv_need_,  \
                                                     sizeof(*(v)));            \
            void *vv_p_;                                                       \
            if (!vv_cap_ || !VVECTOR_CAPACITY_(cap, vv_cap_))                  \
                common::out_of_memory();                                       \
            vv_p_ = realloc((v), vv_cap_ * sizeof(*(v)));                      \
            if (!vv_p_)                                                        \
                common::out_of_memory();                                       \
            (v) = (decltype(v))vv_p_;                                          \
            (cap) = (decltype(cap))vv_cap_;                                    \
        }                                                                      \
    } while (0)

#define VVECTOR_APPEND(v, n, cap, x)                                           \
    do {                                                                       \
        VVECTOR_NEED(v, n, cap, 1);                                            \
        (v)[(n)++] = (x);                                                      \
    } while (0)

#define VVECTOR_NEED_IN(alloc, v, n, cap, k)                                   \
    do {                                                                       \
        size_t vv_need_ = (size_t)(n) + (size_t)(k);                           \
        if (vv_need_ < (size_t)(n))                                            \
            common::out_of_memory();                                           \
        if (vv_need_ > (size_t)(cap)) {                                        \
            size_t vv_cap_ = common::vector_capacity((size_t)(cap), vv_need_,  \
                                                     sizeof(*(v)));            \
            void *vv_p_;                                                       \
            if (!vv_cap_ || !VVECTOR_CAPACITY_(cap, vv_cap_))                  \
                common::out_of_memory();                                       \
            vv_p_ = alloc(vv_cap_ * sizeof(*(v)));                             \
            if ((n))                                                           \
                memcpy(vv_p_, (v), (size_t)(n) * sizeof(*(v)));                \
            (v) = (decltype(v))vv_p_;                                          \
            (cap) = (decltype(cap))vv_cap_;                                    \
        }                                                                      \
    } while (0)

#define VVECTOR_APPEND_IN(alloc, v, n, cap, x)                                 \
    do {                                                                       \
        VVECTOR_NEED_IN(alloc, v, n, cap, 1);                                  \
        (v)[(n)++] = (x);                                                      \
    } while (0)

/*
 * The growable array: std::vector's names and interface, as far as we use it.
 *
 * What differs from the standard library's: the elements are trivially
 * copyable, moved by realloc or memcpy and never destroyed; there are fewer
 * than 2^32; an index may be any integer; copying a vector copies the handle; reserve() leaves room to grow
 * as push_back() does (doubling from 8); an allocation that fails ends the job
 * (fail.h).  Of its own it has extend() and resize_for_overwrite(), whose new
 * elements the caller sets, and release().
 *
 * Zero bytes are an empty vector, so one may be in a structure that is cleared
 * with memset, and it has no destructor: release() gives the memory back.  One
 * that does so at the end of its scope is an Owned<vector<T>>
 * (allocator.h).
 */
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
    /* the elements of a range that is not of this vector */
    template <typename Range> void append_range(const Range &range)
    {
        auto n = static_cast<size_t>(range.end() - range.begin());
        if (n)
            memcpy(static_cast<void *>(extend(n)), range.begin(),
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
    void clear()
    {
        count = 0;
    }
    void release()
    {
        memory.release(elements);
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
        size_t wanted = common::vector_capacity(room, n, sizeof(T));
        if (!wanted || wanted > UINT32_MAX)
            common::out_of_memory();
        if constexpr (requires { memory.reallocate(elements, n); }) {
            elements = static_cast<T *>(memory.reallocate(
                static_cast<void *>(elements), wanted * sizeof(T)));
        } else {
            void *moved = memory.allocate(wanted * sizeof(T));
            if (count)
                memcpy(moved, static_cast<const void *>(elements),
                       count * sizeof(T));
            memory.release(elements);
            elements = static_cast<T *>(moved);
        }
        room = static_cast<uint32_t>(wanted);
    }

    [[no_unique_address]] Allocator memory{};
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

#ifdef __cplusplus
/* in C++ the struct is one type per element type, with begin() and end() for
   a range-based for over its n elements: for (auto &x : vec) */
template <class T> struct Vector {
    T *v;
    uint32_t n, cap;

    T *begin() const
    {
        return v;
    }

    T *end() const
    {
        return v + n;
    }
};
#define VVECTOR(T) common::Vector<T>
/* the arena-only form of the linker (see above) */
#define VVEC(T) common::Vector<T>
#else
#define VVECTOR(T)                                                             \
    struct {                                                                   \
        T *v;                                                                  \
        uint32_t n, cap;                                                       \
    }

/* the arena-only form of the linker (see above) */
#define VVEC(T)                                                                \
    struct {                                                                   \
        T *v;                                                                  \
        uint32_t n, cap;                                                       \
    }
#endif
#define VVEC_PUSH(a, x, alloc)                                                 \
    do {                                                                       \
        if ((a).n == (a).cap) {                                                \
            uint32_t vvec_cap_ = (a).cap ? (a).cap * 2 : 8;                    \
            void *vvec_v_ = alloc(vvec_cap_ * sizeof(*(a).v));                 \
            if ((a).n)                                                         \
                memcpy(vvec_v_, (a).v, (a).n * sizeof(*(a).v));                \
            (a).v = (decltype((a).v))vvec_v_;                                  \
            (a).cap = vvec_cap_;                                               \
        }                                                                      \
        (a).v[(a).n++] = (x);                                                  \
    } while (0)

} // namespace common
#endif

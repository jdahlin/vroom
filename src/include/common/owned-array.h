/*
 * owned-array.h: a growable array that owns its elements, moves and does not
 * copy, and gives its memory back at the end of its scope.
 *
 * What it has beyond vector.h's: a subscript is checked in every build, and may
 * be a type of its own for each table (Index); run() reads through the array,
 * so that a loop over it may append; clone_from() maps a large array copy on
 * write where Memory has page snapshots; and in an ASan build a small array
 * moves at every append, so that a reference kept across one is reported.
 *
 * Memory is an allocator without state (allocator.h).  The C++ front end's
 * counts its calls and has snapshots (frontend/cplusplus/owned.h).
 */
#ifndef VCC_COMMON_OWNED_ARRAY_H
#define VCC_COMMON_OWNED_ARRAY_H

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include <algorithm>
#include <atomic>
#include <type_traits>

#include "common/allocator.h"
#include "common/asan.h"
#include "common/attributes.h"
#include "common/fail.h"

namespace common
{

/* the position of an index in its table: a plain size_t here, and an
   overload for each index type beside it (the C++ front end's: table-index.h) */
inline size_t table_slot(size_t i)
{
    return i;
}

/* an element asked for that is not there: an internal error, in every build;
   the failure is a call with no arguments, so each checked access costs one
   compare and one branch of a few bytes */
[[noreturn, gnu::cold, gnu::noinline]] inline void element_out_of_range()
{
    VBUG("index out of an array's bounds");
}

inline constexpr void check_element(bool there)
{
#ifdef HACK_NO_CHECKS
    (void)there;
#else
    if (!there) [[unlikely]]
        element_out_of_range();
#endif
}

/* A run of count elements that belong to someone else.  A subscript is
   checked in every build, and the pointer is had only by asking (data()),
   so a run does not lose its length on the way. */
template <typename T> class CheckedSpan
{
  public:
    CheckedSpan() = default;
    CheckedSpan(T *first, size_t count) : elements(first), length(count)
    {
        check_element(count <= UINT32_MAX);
    }
    template <size_t N> CheckedSpan(T (&array)[N]) : elements(array), length(N)
    {
    }
    /* a run of T is a run of const T */
    template <typename U>
        requires(std::is_same_v<const U, T> && !std::is_same_v<U, T>)
    CheckedSpan(CheckedSpan<U> run) : elements(run.data()), length(run.size())
    {
    }
    bool empty() const
    {
        return length == 0;
    }
    T &operator[](size_t i) const
    {
        check_element(i < length);
        return elements[i];
    }
    T *data() const
    {
        return elements;
    }
    uint32_t size() const
    {
        return static_cast<uint32_t>(length);
    }
    T *begin() const
    {
        return elements;
    }
    T *end() const
    {
        return elements + length;
    }

  private:
    T *elements = nullptr;
    size_t length = 0;
};

/*
 * Whether a table may hold a T: its bytes may be moved (realloc).  A type
 * with a copy constructor of its own, whose bytes may still be moved,
 * specializes this.
 */
template <typename T>
inline constexpr bool relocatable_record = std::is_trivially_copyable_v<T>;

/* a run of a table: elements [first, first + n), checked against the
   table when made and each subscript against n; every access reads the
   table's storage again (OwnedArray::run) */
template <typename Table, typename T> class TableRun
{
  public:
    TableRun(Table &t, size_t first_, size_t n_)
        : table(&t), first(first_), n(static_cast<uint32_t>(n_))
    {
        check_element(first_ + n_ <= t.size());
    }
    uint32_t size() const
    {
        return n;
    }
    bool empty() const
    {
        return n == 0;
    }
    T &operator[](size_t i) const
    {
        check_element(i < n);
        return table->data()[first + i];
    }
    struct Iterator {
        Table *table;
        size_t at;
        T &operator*() const
        {
            return table->data()[at];
        }
        Iterator &operator++()
        {
            ++at;
            return *this;
        }
        bool operator!=(const Iterator &o) const
        {
            return at != o.at;
        }
    };
    Iterator begin() const
    {
        return {table, first};
    }
    Iterator end() const
    {
        return {table, first + n};
    }

  private:
    Table *table;
    size_t first;
    uint32_t n;
};

/* Memory with page snapshots, beside an allocator's functions (allocator.h):
 *   int snapshot_make(const void *p, size_t bytes);   the bytes published, or -1
 *   void *snapshot_map(int snapshot, size_t bytes, size_t room);
 *                                          room bytes that start as them, copied
 *                                          on write; null if there are none
 *   void snapshot_unmap(void *p, size_t room);
 *   void snapshot_close(int snapshot);
 * (port/page-snapshot.h's PageSnapshots) */
template <typename Memory>
concept has_snapshots = requires(void *p) { Memory::snapshot_make(p, 1); };

/* an array's published bytes, made by the first that asks (maybe several
   threads at once); -1 where the host has no snapshots */
template <typename Memory>
int snapshot_published(int &snapshot, const void *p, size_t bytes)
{
    int published = std::atomic_ref(snapshot).load(std::memory_order_acquire);
    if (published >= 0)
        return published;
    published = Memory::snapshot_make(p, bytes);
    if (published < 0)
        return published;
    int none = -1;
    if (std::atomic_ref(snapshot).compare_exchange_strong(none, published))
        return published;
    Memory::snapshot_close(published);
    return none;
}

/* the ASan build's exact growth (OwnedArray::grow) */
inline constexpr size_t asan_exact_growth_below = 1024;

/* Index: the type operator[] takes.  Every subscript is checked, in every
   build; an ASan build also poisons the room past the last element, so a
   pointer from data() that runs past the end is reported too. */
template <typename T, typename Index = size_t, typename Memory = HeapAllocator>
class OwnedArray
{
    /* the elements are moved with realloc and never destroyed */
    static_assert(relocatable_record<T> && std::is_trivially_destructible_v<T>,
                  "OwnedArray<T>: T is not trivially copyable");

  public:
    OwnedArray() = default;
    ~OwnedArray()
    {
        release();
        drop_snapshot();
    }
    OwnedArray(const OwnedArray &) = delete;
    OwnedArray &operator=(const OwnedArray &) = delete;
    OwnedArray(OwnedArray &&other) noexcept
        : elements(other.elements), count(other.count),
          capacity(other.capacity), mapped(other.mapped),
          snapshot(other.snapshot)
    {
        other.snapshot = -1;
        other.elements = nullptr;
        other.count = other.capacity = other.mapped = 0;
    }
    OwnedArray &operator=(OwnedArray &&other) noexcept
    {
        if (this != &other) {
            release();
            /* (the published pages are those of the elements, and go along) */
            drop_snapshot();
            snapshot = other.snapshot;
            other.snapshot = -1;
            elements = other.elements;
            count = other.count;
            capacity = other.capacity;
            mapped = other.mapped;
            other.elements = nullptr;
            other.count = other.capacity = other.mapped = 0;
        }
        return *this;
    }

    /* room for at least n elements: almost always there, so only the test
       is inline (capacity is a uint32_t, so a longer n is grow's) */
    void reserve(size_t n)
    {
        if (n > capacity) [[unlikely]]
            grow(n);
    }
    /* room for n elements and no more, when it has none yet: one of many
       arrays that mostly stay short of reserve's 16.  (Not of a small array
       in an ASan build, whose every append is to move it: grow) */
    void start_with_room(size_t n)
    {
        if (n > UINT32_MAX)
            common::out_of_memory();
        if constexpr (VCC_ASAN)
            if (n < asan_exact_growth_below)
                return;
        if (!capacity && n)
            set_room(n);
    }
    /* value may be one of this array's own elements, which reserve moves:
       copied before (std::vector's push_back allows the same) */
    T &append(const T &value) VLIFETIMEBOUND
    {
        T copy = value;
        reserve(size_t{count} + 1);
        unpoison(count, size_t{count} + 1);
        elements[count] = copy;
        return elements[count++];
    }
    /* whether an element equals value */
    bool contains(const T &value) const
    {
        for (size_t i = 0; i < count; i++)
            if (elements[i] == value)
                return true;
        return false;
    }
    /* append, unless an element equals value already */
    void append_unique(const T &value)
    {
        if (!contains(value))
            append(value);
    }
    /* n elements more, their bytes unset; returns the first */
    T *extend(size_t n)
    {
        reserve(count + n);
        unpoison(count, count + n);
        T *first = elements + count;
        count += n;
        return first;
    }
    /* n elements: the first ones kept, any new ones unset */
    void resize(size_t n)
    {
        reserve(n);
        unpoison(count, n);
        count = static_cast<uint32_t>(n);
        poison_room();
    }
    /* other's elements.  Where Memory has snapshots, a large array is not
       copied: its pages are published once and mapped copy on write, so
       other must not change from the first clone on */
    void clone_from(const OwnedArray &other)
    {
        if (this == &other)
            return;
        if constexpr (has_snapshots<Memory>)
            if (other.count * sizeof(T) >= snapshot_from && map_from(other))
                return;
        count = 0;
        if (!other.count) {
            poison_room();
            return;
        }
        reserve(other.count);
        unpoison(0, other.count);
        memcpy(static_cast<void *>(elements),
               static_cast<const void *>(other.elements),
               other.count * sizeof(T));
        count = other.count;
        poison_room();
    }
    /* n elements: the first ones kept, any new ones T{} (all of whose
       bytes are zero).  A larger block comes from calloc, whose fresh
       pages stay untouched (not resident) until an element is written */
    void resize_zeroed(size_t n)
    {
        if (n <= count)
            return;
        if (n > UINT32_MAX)
            common::out_of_memory();
        if (n > capacity) {
            const size_t grown = grown_room(n);
            T *p = static_cast<T *>(Memory::allocate_zeroed(grown * sizeof(T)));
            unpoison_room();
            if (count)
                memcpy(static_cast<void *>(p),
                       static_cast<const void *>(elements), count * sizeof(T));
            release();
            elements = p;
            capacity = static_cast<uint32_t>(grown);
            unpoison(count, n);
            count = static_cast<uint32_t>(n);
            poison_room();
            return;
        }
        unpoison(count, n);
        memset(static_cast<void *>(elements + count), 0,
               (n - count) * sizeof(T));
        count = static_cast<uint32_t>(n);
        poison_room();
    }
    uint32_t hack_size() const { return std::atomic_ref(const_cast<uint32_t &>(count)).load(std::memory_order_acquire); }
    void hack_extend(size_t n) { count = static_cast<uint32_t>(n); }
    /* the first n elements kept (n at most size()) */
    void truncate(size_t n)
    {
        check_element(n <= count);
        count = static_cast<uint32_t>(n);
        poison_room();
    }
    void clear()
    {
        count = 0;
        poison_room();
    }

    T &operator[](Index i) VLIFETIMEBOUND
    {
        check_element(table_slot(i) < count);
        return elements[table_slot(i)];
    }
    const T &operator[](Index i) const VLIFETIMEBOUND
    {
        check_element(table_slot(i) < count);
        return elements[table_slot(i)];
    }
    /* count elements from first, checked once against the table: a
       record's run, read through the table on every access, so that a
       loop over it may append to the table (which moves it) */
    TableRun<const OwnedArray, const T> run(size_t first, size_t n) const
    {
        return {*this, first, n};
    }
    TableRun<OwnedArray, T> run(size_t first, size_t n)
    {
        return {*this, first, n};
    }
    T &back() VLIFETIMEBOUND
    {
        check_element(count);
        return elements[count - 1];
    }
    const T &back() const VLIFETIMEBOUND
    {
        check_element(count);
        return elements[count - 1];
    }
    T *data()
    {
        return elements;
    }
    const T *data() const
    {
        return elements;
    }
    uint32_t size() const
    {
        return static_cast<uint32_t>(count);
    }
    /* the elements there is room for before the array moves */
    uint32_t room() const
    {
        return capacity;
    }
    bool empty() const
    {
        return count == 0;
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

  private:
    /* the room to make for n elements: twice what there is, from 16 */
    size_t grown_room(size_t n) const
    {
        const size_t cap = capacity;
        size_t grown = 16;
        if (cap)
            grown = std::min(cap * 2, size_t{UINT32_MAX});
        return std::max(grown, n);
    }
    [[gnu::noinline]] void grow(size_t n)
    {
        /* size() is a uint32_t: no array grows past that */
        if (n > UINT32_MAX)
            common::out_of_memory();
        size_t grown = grown_room(n);
        /* in the ASan build a small array grows by what it needs, so every
           append moves it (ASan's realloc never grows in place) and a
           reference kept across one reads freed memory, which ASan reports;
           a large one doubles, so that a test does not copy quadratically */
        if constexpr (VCC_ASAN)
            if (n < asan_exact_growth_below)
                grown = n;
        set_room(grown);
    }
    void set_room(size_t grown)
    {
        /* (reallocate copies the whole block) */
        unpoison_room();
        T *p = nullptr;
        if (mapped) {
            p = static_cast<T *>(Memory::allocate(grown * sizeof(T)));
            if (count)
                memcpy(static_cast<void *>(p),
                       static_cast<const void *>(elements), count * sizeof(T));
            release();
        } else
            p = static_cast<T *>(Memory::reallocate(
                static_cast<void *>(elements), grown * sizeof(T)));
        elements = p;
        capacity = static_cast<uint32_t>(grown);
        poison_room();
    }
    /* elements [from, to) may be used */
    void unpoison(size_t from, size_t to)
    {
        if (to > from)
            common::asan_unpoison(elements + from, (to - from) * sizeof(T));
    }
    void unpoison_room()
    {
        unpoison(count, capacity);
    }
    void poison_room()
    {
        if (capacity > count)
            common::asan_poison(elements + count,
                                (capacity - count) * sizeof(T));
    }

    static constexpr size_t snapshot_from = 64 * 1024;
    void release()
    {
        if constexpr (has_snapshots<Memory>)
            if (mapped) {
                unpoison_room();
                Memory::snapshot_unmap(static_cast<void *>(elements),
                                       static_cast<size_t>(mapped) << 20);
                mapped = 0;
                elements = nullptr;
                return;
            }
        /* OPTIMIZATION: most arrays that are destroyed never held anything */
        if (elements)
            Memory::release(elements);
        elements = nullptr;
    }
    void drop_snapshot()
    {
        if constexpr (has_snapshots<Memory>)
            if (snapshot >= 0)
                Memory::snapshot_close(snapshot);
        snapshot = -1;
    }
    bool map_from(const OwnedArray &other)
    {
        size_t bytes = other.count * sizeof(T);
        int published =
            snapshot_published<Memory>(other.snapshot, other.elements, bytes);
        if (published < 0)
            return false;
        /* room to grow into before the elements move to the heap */
        size_t room = (bytes * 4 + 0xfffff) & ~static_cast<size_t>(0xfffff);
        void *p = Memory::snapshot_map(published, bytes, room);
        if (!p)
            return false;
        unpoison_room();
        release();
        elements = static_cast<T *>(p);
        mapped = static_cast<uint32_t>(room >> 20);
        capacity = static_cast<uint32_t>(room / sizeof(T));
        count = other.count;
        poison_room();
        return true;
    }
    T *elements = nullptr;
    /* (32 bits, as reserve's bound: the arrays in the parser's and the
       analysis' recursive frames stay three words) */
    uint32_t count = 0, capacity = 0;
    /* the address space mapped at elements, in MiB, or 0 */
    uint32_t mapped = 0;
    mutable int snapshot = -1; /* this array's published pages */
};

/* placement in storage a container or an owner allocated (the C++ runtime's
   operator new is not linked) */
struct OwnedPlacement {};

} // namespace common

inline void *operator new(size_t, common::OwnedPlacement, void *p) noexcept
{
    return p;
}

#endif

/*
 * owned.h: the C++ front end's memory, held by owners.
 *
 * Code in src/frontend/cplusplus and src/include/frontend/cplusplus never
 * calls free(), malloc(), realloc() or strdup() itself
 * (the pre-commit hook no-raw-allocation enforces it): what it allocates
 * belongs to one of the owners below, whose destructor gives it back when
 * the owner goes out of scope (RAII).  This header is the one place those
 * functions are called.
 *
 *   owned_array<T>   a growable array of trivially copyable T
 *   owned_buffer     a vbuffer (common/buffer.h) freed at the end of scope
 *   owned_string     a copy of some characters, NUL-terminated
 *
 * Owners move and do not copy.  An allocation that fails ends the job
 * ("out of memory", common/fail.h): the front end has no way to continue
 * without the memory, and exceptions are off.
 */
#ifndef VCC_FRONTEND_CPLUSPLUS_OWNED_H
#define VCC_FRONTEND_CPLUSPLUS_OWNED_H

#include <atomic>
#include "port/page-snapshot.h"
#include <stddef.h>
#include <stdlib.h>
#include <string.h>

#include <algorithm>
#include <array>
#include <type_traits>

#include "common/asan.h"
#include "common/attributes.h"
#include "frontend/cplusplus/c-headers.h"
#include "common/fail.h"
#include "frontend/cplusplus/standard-iterator.h"

namespace cplusplus
{

/* The front end's memory is malloc's.  heap_calls: how many allocations
   and reallocations the process has made through these, for measurements
   (-fcxx-sema2-statistics) */
inline std::atomic<uint64_t> heap_calls{0};

inline void *heap_malloc(size_t n)
{
    heap_calls.fetch_add(1, std::memory_order_relaxed);
    return ::malloc(n);
}

inline void *heap_calloc(size_t n, size_t size)
{
    heap_calls.fetch_add(1, std::memory_order_relaxed);
    return ::calloc(n, size);
}

inline void heap_free(void *p)
{
    ::free(p);
}

inline void *heap_realloc(void *p, size_t n)
{
    heap_calls.fetch_add(1, std::memory_order_relaxed);
    return ::realloc(p, n);
}

/* the position of an index in its table: a plain size_t here, and an
   overload for each index type (table-index.h) */
inline size_t table_slot(size_t i)
{
    return i;
}

/* an element asked for that is not there: an internal error, in every build */
/* the failure is a call with no arguments, so each checked access costs one
   compare and one branch of a few bytes */
[[noreturn, gnu::cold, gnu::noinline]] inline void element_out_of_range()
{
    VBUG("index out of an array's bounds");
}

inline constexpr void check_element(bool there)
{
    if (!there) [[unlikely]]
        element_out_of_range();
}

/* A run of count elements that belong to someone else.  A subscript is
   checked in an ASan build, and the pointer is had only by asking (data()),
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

/* for (auto [i, x] : enumerate(run)): each element of a run with its
   position, for a loop that needs both (no subscript) */
template <typename T> struct Enumerated {
    uint32_t index;
    T &element;
};
template <typename Range> class Enumerate
{
    using Inner = decltype(static_cast<const Range *>(nullptr)->begin());

  public:
    explicit Enumerate(Range r) : range(r)
    {
    }
    struct Iterator {
        Inner at;
        uint32_t index;
        auto operator*() const
        {
            return Enumerated<std::remove_reference_t<decltype(*at)>>{index,
                                                                      *at};
        }
        Iterator &operator++()
        {
            ++at;
            ++index;
            return *this;
        }
        bool operator!=(const Iterator &o) const
        {
            return at != o.at;
        }
    };
    Iterator begin() const
    {
        return {range.begin(), 0};
    }
    Iterator end() const
    {
        return {range.end(), range.size()};
    }

  private:
    Range range;
};
template <typename Range> Enumerate<Range> enumerate(Range range)
{
    return Enumerate<Range>(range);
}

/* Index: the type operator[] takes.  In an ASan build every subscript is
   checked, and the room past the last element is poisoned, so a pointer
   from data() that runs past the end is reported too. */
/* the ASan build's exact growth (OwnedArray::grow) */
inline constexpr size_t asan_exact_growth_below = 1024;

template <typename T, typename Index = size_t> class OwnedArray
{
    /* the elements are moved with realloc and never destroyed */
    static_assert(relocatable_record<T> && std::is_trivially_destructible_v<T>,
                  "owned_array<T>: T is not trivially copyable");

  public:
    OwnedArray() = default;
    ~OwnedArray()
    {
        release();
        if (snapshot >= 0)
            port::page_snapshot_close(snapshot);
    }
    OwnedArray(const OwnedArray &) = delete;
    OwnedArray &operator=(const OwnedArray &) = delete;
    OwnedArray(OwnedArray &&other) noexcept
        : elements(other.elements), count(other.count),
          capacity(other.capacity), mapped(other.mapped)
    {
        other.elements = nullptr;
        other.count = other.capacity = other.mapped = 0;
    }
    OwnedArray &operator=(OwnedArray &&other) noexcept
    {
        if (this != &other) {
            release();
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
        reserve(count + 1);
        unpoison(count, count + 1);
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
    /* other's elements.  A large array is not copied: its pages are
       published once and mapped copy on write, so other must not change
       from the first clone on */
    void clone_from(const OwnedArray &other)
    {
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
            size_t grown = 16;
            if (capacity)
                grown = capacity * 2;
            grown = std::max(grown, n);
            T *p = static_cast<T *>(heap_calloc(grown, sizeof(T)));
            if (!p)
                common::out_of_memory();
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
    /* count elements from first, checked: a record's run of this table */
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
    [[gnu::noinline]] void grow(size_t n)
    {
        /* size() is a uint32_t: no array grows past that */
        if (n > UINT32_MAX)
            common::out_of_memory();
        size_t grown = 16;
        if (capacity)
            grown = capacity * 2;
        grown = std::max(grown, n);
        /* in the ASan build a small array grows by what it needs, so every
           append moves it (ASan's realloc never grows in place) and a
           reference kept across one reads freed memory, which ASan reports;
           a large one doubles, so that a test does not copy quadratically.
           (Not under -fpch-image: the image allocator keeps a block in place
           while it fits its size class.) */
        if constexpr (VCC_ASAN)
            if (n < asan_exact_growth_below)
                grown = n;
        set_room(grown);
    }
    void set_room(size_t grown)
    {
        /* (realloc copies the whole block) */
        unpoison_room();
        T *p = nullptr;
        if (mapped) {
            p = static_cast<T *>(heap_malloc(grown * sizeof(T)));
            if (p && count)
                memcpy(static_cast<void *>(p),
                       static_cast<const void *>(elements), count * sizeof(T));
            if (p)
                release();
        } else
            p = static_cast<T *>(
                heap_realloc(static_cast<void *>(elements), grown * sizeof(T)));
        if (!p)
            common::out_of_memory();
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
        if (mapped) {
            unpoison_room();
            port::page_snapshot_unmap(static_cast<void *>(elements),
                                      static_cast<size_t>(mapped) << 20);
            mapped = 0;
        } else
            heap_free(elements);
        elements = nullptr;
    }
    bool map_from(const OwnedArray &other)
    {
        size_t bytes = other.count * sizeof(T);
        int memory =
            std::atomic_ref(other.snapshot).load(std::memory_order_acquire);
        if (memory < 0) {
            memory = port::page_snapshot_make(other.elements, bytes);
            if (memory < 0)
                return false;
            int none = -1;
            if (!std::atomic_ref(other.snapshot)
                     .compare_exchange_strong(none, memory)) {
                port::page_snapshot_close(memory);
                memory = none;
            }
        }
        /* room to grow into before the elements move to the heap */
        size_t room = (bytes * 4 + 0xfffff) & ~static_cast<size_t>(0xfffff);
        void *p = port::page_snapshot_map(memory, bytes, room);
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

/* The bytes that analyses borrow in nested frames (ScratchFrame), last in
   first out: a temporary list costs no allocation once the stack has grown
   to the deepest nesting met.  Its growths are counted apart from the
   persistent tables', so that a measurement can tell them apart. */
class Scratch
{
  public:
    Scratch() = default;
    Scratch(const Scratch &) = delete;
    Scratch &operator=(const Scratch &) = delete;
    /* how often the stack grew (an allocation each) */
    uint32_t growths() const
    {
        return grown;
    }
    uint32_t room() const
    {
        return bytes.room();
    }

  private:
    template <typename> friend class ScratchFrame;
    /* n more bytes on top, their first */
    unsigned char *push(size_t n)
    {
        if (bytes.size() + n > bytes.room())
            grow(bytes.size() + n);
        return bytes.extend(n);
    }
    /* room for n bytes, at least twice the room there was; the outgrown
       block stays, so that a frame's span() can still be read: all of them
       together are smaller than the stack */
    void grow(size_t n)
    {
        OwnedArray<unsigned char> larger;
        larger.reserve(
            std::max({n, size_t{bytes.room()} * 2, size_t{first_room}}));
        if (!bytes.empty())
            memcpy(larger.extend(bytes.size()), bytes.data(), bytes.size());
        outgrown[grown++] = std::move(bytes);
        bytes = std::move(larger);
    }
    static constexpr size_t first_room = 4096;
    OwnedArray<unsigned char> bytes;
    /* (a growth doubles 32 bits of room: no more than these) */
    std::array<OwnedArray<unsigned char>, 32> outgrown;
    uint32_t grown = 0;
};

/* the Ts a frame appended to the scratch, released when it ends.  A frame
   appends only while it is the top one (any inner frame ended); its
   elements are read by value, since an inner frame may move the stack
   (what span() gave stays readable until the frame ends) */
template <typename T> class ScratchFrame
{
    static_assert(relocatable_record<T> && std::is_trivially_destructible_v<T>,
                  "ScratchFrame<T>: T is not trivially copyable");

  public:
    explicit ScratchFrame(Scratch &scratch)
        : scratch(scratch), base(scratch.bytes.size())
    {
        size_t aligned = (base + alignof(T) - 1) & ~(alignof(T) - 1);
        scratch.push(aligned - base);
        first = static_cast<uint32_t>(aligned);
    }
    ~ScratchFrame()
    {
        scratch.bytes.truncate(base);
    }
    ScratchFrame(const ScratchFrame &) = delete;
    ScratchFrame &operator=(const ScratchFrame &) = delete;

    void append(const T &value)
    {
        check_element(scratch.bytes.size() == first + count * sizeof(T));
        memcpy(static_cast<void *>(scratch.push(sizeof(T))),
               static_cast<const void *>(&value), sizeof(T));
        count++;
    }
    uint32_t size() const
    {
        return count;
    }
    bool empty() const
    {
        return count == 0;
    }
    T operator[](size_t i) const
    {
        check_element(i < count);
        return *at(i);
    }
    void set(size_t i, const T &value)
    {
        check_element(i < count);
        memcpy(static_cast<void *>(at(i)), static_cast<const void *>(&value),
               sizeof(T));
    }
    T back() const
    {
        return (*this)[count - 1];
    }
    /* the first n elements kept, the others released (the frame is the
       top one) */
    void truncate(uint32_t n)
    {
        check_element(n <= count &&
                      scratch.bytes.size() == first + count * sizeof(T));
        scratch.bytes.truncate(first + n * sizeof(T));
        count = n;
    }
    bool contains(const T &value) const
    {
        for (uint32_t i = 0; i < count; i++)
            if (*at(i) == value)
                return true;
        return false;
    }
    /* the elements as they are now, readable until the frame ends (a later
       set() may not show in it) */
    CheckedSpan<const T> span() const VLIFETIMEBOUND
    {
        if (!count)
            return CheckedSpan<const T>();
        return CheckedSpan<const T>(at(0), count);
    }

    class Iterator : public BidirectionalIterator<Iterator, T>
    {
      public:
        Iterator() = default;
        Iterator(const ScratchFrame *frame, uint32_t i) : frame(frame), i(i)
        {
        }
        T operator*() const
        {
            return (*frame)[i];
        }
        Iterator &operator++()
        {
            i++;
            return *this;
        }
        Iterator &operator--()
        {
            i--;
            return *this;
        }
        /* (iterators of one frame) */
        friend bool operator==(Iterator a, Iterator b)
        {
            return a.i == b.i;
        }

      private:
        const ScratchFrame *frame{};
        uint32_t i = 0;
    };
    Iterator begin() const
    {
        return Iterator(this, 0);
    }
    Iterator end() const
    {
        return Iterator(this, count);
    }

  private:
    /* the T this frame appended i-th */
    T *at(size_t i) const
    {
        /* the bytes are a T's, memcpy'd there by append
           at T's alignment (T is trivially copyable, an implicit-lifetime
           type) */
        return static_cast<T *>(
            static_cast<void *>(&scratch.bytes[first + i * sizeof(T)]));
    }

    Scratch &scratch;
    uint32_t base;
    uint32_t first = 0;
    uint32_t count = 0;
};

/*
 * A vbuffer whose storage is freed with the owner.  The first bytes are in
 * the owner itself (VBUFFER_INLINE): most buffers hold one spelling or one
 * path, and a function that makes one for every token must not allocate for
 * it (doc/RESEARCH-cxx-performance.md, finding 2).  An owner therefore does
 * not move.
 */
class OwnedBuffer
{
  public:
    OwnedBuffer()
    {
        common::buffer_inline(&buffer, first_bytes, sizeof first_bytes);
    }
    ~OwnedBuffer()
    {
        if (!(buffer.flags & common::VbufferInline))
            heap_free(buffer.p);
    }
    OwnedBuffer(const OwnedBuffer &) = delete;
    OwnedBuffer &operator=(const OwnedBuffer &) = delete;

    common::Buffer *get()
    {
        return &buffer;
    }
    common::Buffer *operator->()
    {
        return &buffer;
    }
    const char *data() const
    {
        return buffer.p;
    }
    size_t size() const
    {
        return buffer.n;
    }
    void clear()
    {
        buffer.n = 0;
    }

  private:
    common::Buffer buffer;
    char first_bytes[128];
};

/* objects of any type T, each made in place at an address that does not
   change, all destroyed with the owner (the source files of a translation
   unit and their lexers, which refer to each other) */
/* placement in storage owned_objects allocated (the C++ runtime's operator
   new is not linked) */
struct OwnedPlacement {};

} // namespace cplusplus

inline void *operator new(size_t, cplusplus::OwnedPlacement, void *p) noexcept
{
    return p;
}

namespace cplusplus
{

/* one object on the front end's heap (the image zone while it is on) rather
   than on the stack: what a precompiled header's image holds is reachable
   from such objects, and the stack is not in the image.  Built in place,
   destroyed with the owner; the reference it hands out replaces the local. */
template <typename T> class OwnedObject
{
  public:
    template <typename... Arguments>
    explicit OwnedObject(Arguments &&...arguments)
        : object(construct(static_cast<Arguments &&>(arguments)...))
    {
    }
    ~OwnedObject()
    {
        object->~T();
        heap_free(object);
    }
    OwnedObject(const OwnedObject &) = delete;
    OwnedObject &operator=(const OwnedObject &) = delete;
    T &operator*() const
    {
        return *object;
    }

  private:
    template <typename... Arguments>
    static T *construct(Arguments &&...arguments)
    {
        void *storage = heap_malloc(sizeof(T));
        if (!storage)
            common::out_of_memory();
        return new (OwnedPlacement{}, storage)
            T(static_cast<Arguments &&>(arguments)...);
    }
    T *object;
};

/* set in a forked child that exits when its job is done, so nothing needs
   to be torn down (vbuild --prefix-server) */
inline bool process_ends_after_job = false;

template <typename T, typename Index = size_t> class OwnedObjects
{
  public:
    OwnedObjects() = default;
    ~OwnedObjects()
    {
        if (process_ends_after_job)
            return;
        for (size_t i = pointers.size(); i-- > 0;) {
            if (!pointers[i])
                continue;
            pointers[i]->~T();
            heap_free(pointers[i]);
        }
    }
    OwnedObjects(const OwnedObjects &) = delete;
    OwnedObjects &operator=(const OwnedObjects &) = delete;

    template <typename... A> T &make(A &&...arguments)
    {
        void *storage = heap_malloc(sizeof(T));
        if (!storage)
            common::out_of_memory();
        T *object =
            new (OwnedPlacement{}, storage) T(static_cast<A &&>(arguments)...);
        pointers.append(object);
        return *object;
    }
    T &operator[](Index i) VLIFETIMEBOUND
    {
        return at(table_slot(i));
    }
    const T &operator[](Index i) const VLIFETIMEBOUND
    {
        return at(table_slot(i));
    }
    /* base's objects, each copied into this one by copy the first time it is
       asked for (a const access too: T may cache in mutable members); base
       must not change meanwhile.  Those already made here are copied now. */
    void copy_on_access(const OwnedObjects &from, void (*copy)(T &, const T &))
    {
        base = &from;
        copy_object = copy;
        materialize = [](const OwnedObjects &self, size_t i) {
            void *storage = heap_malloc(sizeof(T));
            if (!storage)
                common::out_of_memory();
            T *object = new (OwnedPlacement{}, storage) T();
            /* (from a base that is itself a copy, its object is made) */
            self.copy_object(*object, self.base->at(i));
            self.pointers[i] = object;
        };
        size_t made = pointers.size();
        for (size_t i = 0; i < made && i < from.pointers.size(); i++)
            copy(*pointers[i], *from.pointers[i]);
        for (size_t i = made; i < from.pointers.size(); i++)
            pointers.append(nullptr);
    }
    uint32_t size() const
    {
        return pointers.size();
    }

  private:
    T &at(size_t i) const
    {
        if (!pointers[i]) [[unlikely]]
            materialize(*this, i);
        return *pointers[i];
    }
    mutable OwnedArray<T *> pointers;
    const OwnedObjects *base = nullptr;
    void (*copy_object)(T &, const T &) = nullptr;
    /* set by copy_on_access, which alone needs T to be default-made */
    void (*materialize)(const OwnedObjects &, size_t) = nullptr;
};

/* a NUL-terminated copy of n characters */
class OwnedString
{
  public:
    OwnedString() = default;
    OwnedString(const char *s, size_t n)
    {
        characters = static_cast<char *>(heap_malloc(n + 1));
        if (!characters)
            common::out_of_memory();
        memcpy(characters, s, n);
        characters[n] = 0;
    }
    ~OwnedString()
    {
        heap_free(characters);
    }
    OwnedString(const OwnedString &) = delete;
    OwnedString &operator=(const OwnedString &) = delete;
    OwnedString(OwnedString &&other) noexcept : characters(other.characters)
    {
        other.characters = nullptr;
    }
    OwnedString &operator=(OwnedString &&other) noexcept
    {
        if (this != &other) {
            heap_free(characters);
            characters = other.characters;
            other.characters = nullptr;
        }
        return *this;
    }
    const char *c_str() const
    {
        if (!characters)
            return "";
        return characters;
    }

  private:
    char *characters = nullptr;
};

/*
 * The records of an append-only array by a key of theirs: a chain per key,
 * in the array's order.  Keys are dense numbers (entities, identifiers), so
 * they index the chains' ends directly.  update() takes in the records
 * appended since the last call; a record's key must not change.
 */
class RecordChains
{
  public:
    /* Records: an owned_array or a stable_array (record_table) */
    template <typename Records, typename Key>
    void update(const Records &records, Key key)
    {
        for (size_t i = next.size(); i < records.size(); i++) {
            size_t k = table_slot(key(records.begin()[i]));
            Chain &ends = ends_of(k);
            auto at = static_cast<uint32_t>(i + 1);
            if (ends.last)
                next[ends.last - 1] = at;
            else
                ends.first = at;
            ends.last = at;
            next.append(0);
        }
    }
    /* a record's index plus one, 0 at the chain's end */
    template <typename Key> uint32_t first(Key key) const
    {
        size_t k = table_slot(key);
        if (k / PAGE < page_of.size() && page_of[k / PAGE])
            return chains[(page_of[k / PAGE] - 1) * PAGE + k % PAGE].first;
        return 0;
    }
    uint32_t after(uint32_t record) const
    {
        return next[record - 1];
    }
    /* no records: the records were cleared */
    void clear()
    {
        page_of.clear();
        chains.clear();
        next.clear();
    }
    void clone_from(const RecordChains &other)
    {
        page_of.clone_from(other.page_of);
        chains.clone_from(other.chains);
        next.clone_from(other.next);
    }

  private:
    struct Chain {
        uint32_t first, last;
    };
    /* the chains' ends by key, in pages made for the keys that have
       records: most keys have none, and a table with an end per entity was
       megabytes of zeros.  page_of: a page's number plus one, 0 none */
    static constexpr size_t PAGE = 64;
    Chain &ends_of(size_t k)
    {
        while (page_of.size() <= k / PAGE)
            page_of.append(0);
        if (!page_of[k / PAGE]) {
            Chain *made = chains.extend(PAGE);
            for (size_t i = 0; i < PAGE; i++)
                made[i] = Chain{.first = 0, .last = 0};
            page_of[k / PAGE] = static_cast<uint32_t>(chains.size() / PAGE);
        }
        return chains[(page_of[k / PAGE] - 1) * PAGE + k % PAGE];
    }
    OwnedArray<uint32_t> page_of;
    OwnedArray<Chain> chains;
    OwnedArray<uint32_t> next;
};

} // namespace cplusplus

#endif

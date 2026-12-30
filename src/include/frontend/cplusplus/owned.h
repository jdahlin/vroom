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
 *   OwnedArray<T>    a growable array of trivially copyable T: common/owned-array.h's
 *                    with this memory
 *   OwnedBuffer      a Buffer (common/buffer.h) freed at the end of scope
 *   OwnedString      a copy of some characters, NUL-terminated
 *
 * Owners move and do not copy.  An allocation that fails ends the job
 * ("out of memory", common/fail.h): the front end has no way to continue
 * without the memory, and exceptions are off.
 */
#ifndef VCC_FRONTEND_CPLUSPLUS_OWNED_H
#define VCC_FRONTEND_CPLUSPLUS_OWNED_H

#include <atomic>
#include "common/block-arena.h"
#include "common/bytes.h"
#include "common/owned-array.h"
#include "port/job-regions.h"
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
   (-fcxx-analysis-statistics) */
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

/* those as the containers' memory (common/allocator.h), with page snapshots */
class CountedHeap : public port::PageSnapshots
{
  public:
    static void *allocate(size_t bytes)
    {
        return checked(heap_malloc(bytes));
    }
    static void *allocate_zeroed(size_t bytes)
    {
        return checked(heap_calloc(1, bytes));
    }
    static void *reallocate(void *p, size_t bytes)
    {
        return checked(heap_realloc(p, bytes));
    }
    static void release(void *p)
    {
        heap_free(p);
    }

  private:
    static void *checked(void *p)
    {
        if (!p)
            common::out_of_memory();
        return p;
    }
};

/* common's, by definitions of this namespace: of a using-declaration in a module's interface and in :internal, GCC 14
   finds two and cl none */
constexpr void check_element(bool there)
{
    common::check_element(there);
}
template <typename T> using CheckedSpan = common::CheckedSpan<T>;
using OwnedPlacement = common::OwnedPlacement;
template <typename T>
inline constexpr bool relocatable_record = common::relocatable_record<T>;
inline size_t table_slot(size_t i)
{
    return common::table_slot(i);
}

template <typename T, typename Index = size_t>
using OwnedArray = common::OwnedArray<T, Index, CountedHeap>;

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
        size_t aligned = common::align_up_power(base, alignof(T));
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
 * it.  An owner therefore does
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
        common::buffer_release(&buffer);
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
    common::Buffer buffer{};
    char first_bytes[128];
};

/* one object on the front end's heap rather than on the stack, built in place
   and destroyed with the owner; the reference it hands out replaces the local */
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
        if (port::process_shares_job)
            return;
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

/* set in a process that ends when its job is done (v++ on one file, a child
   vbuild forks for a compile) */
inline bool process_ends_after_job = false;

/* objects of any type T, each made in place at an address that does not
   change, all destroyed with the owner (the source files of a translation
   unit and their lexers, which refer to each other).
   OPTIMIZATION: in blocks, given back together: a unit has a region for every
   block written in it */
template <typename T, typename Index = size_t> class OwnedObjects
{
    static_assert(alignof(T) <= 16);

  public:
    OwnedObjects() = default;
    ~OwnedObjects()
    {
        if (process_ends_after_job)
            return;
        release();
    }
    /* every object destroyed now, before the owner: none is left */
    void release()
    {
        for (size_t i = pointers.size(); i-- > 0;)
            if (pointers[i])
                pointers[i]->~T();
        pointers = {};
        memory.release();
    }
    OwnedObjects(const OwnedObjects &) = delete;
    OwnedObjects &operator=(const OwnedObjects &) = delete;

    template <typename... A> T &make(A &&...arguments)
    {
        T *object = new (OwnedPlacement{}, memory.allocate(sizeof(T)))
            T(static_cast<A &&>(arguments)...);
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
            T *object =
                new (OwnedPlacement{}, self.memory.allocate(sizeof(T))) T();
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
    mutable common::BlockArena<size_t{64} * 1024, CountedHeap> memory;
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

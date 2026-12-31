/*
 * The hash tables.  Every table of the tree is one of these; writing another
 * (a probe loop, buckets, a growth) is refused by `vtest --check hash-tables`,
 * whose list of exceptions says why each is one.
 *
 *   unordered_map<K, V>, unordered_set<K>
 *                     std's names and interface, as far as we use it, so that
 *                     code may move from one to the other: find, contains,
 *                     try_emplace, insert_or_assign, operator[], insert,
 *                     erase, size, empty, clear, reserve, bucket_count, begin
 *                     and end, and the parameters <K, V, hash, equal_to,
 *                     allocator>
 *   HashIndex         from a hash to the index of an entry in an array the
 *                     caller keeps, for entries that are their own keys (an
 *                     interner's records).  The caller compares:
 *                       auto [at, added] = index.try_emplace(hash, records.size(),
 *                           [&](uint32_t i) { return records[i] == record; });
 *                       if (added)
 *                           records.append(record);
 *                     ClearableHashIndex is one that is cleared often
 *   FixedHashIndex<N> a HashIndex whose N slots are its own: no allocation,
 *                     and one can be made at compile time
 *   atomic_table_get  a table of pointers many threads read and add to
 *                     without a lock
 *   Owned<T>          a T that gives its memory back at the end of its scope
 *                     (allocator.h)
 *
 * A string is a key as a StringKey, which keeps its hash; the bytes stay where
 * they are.
 *
 * What differs from the standard library's: the entries are in one array, open
 * addressing with linear probing, doubled at 3/4 full, so inserting or erasing
 * moves them (an iterator or a reference lives until then); keys and values are
 * trivially copyable; copying a table copies the handle, clone_from() the
 * entries; a map's entry has `first` and `second` but is no std::pair (no
 * structured binding); an allocation that fails ends the job (fail.h).  The
 * iteration order depends on the hashes: nothing the user sees may depend on it.
 *
 * A zero table is empty and ready, so one may be in a structure that is
 * cleared with memset, and it has no destructor: release() gives the memory
 * back.  clear() keeps the memory; for all but HashIndex it takes constant
 * time, whatever the table has grown to.
 *
 * Allocator: where the slots come from (allocator.h).
 */
#ifndef VCC_COMMON_HASH_TABLE_H
#define VCC_COMMON_HASH_TABLE_H

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <limits>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <type_traits>
#include <utility>

#include "common/allocator.h"
#include "common/attributes.h"
#include "common/fail.h"
#include "common/hash.h"

namespace common
{

/* an integer's, an enumerator's or a pointer's hash, or that of a class that
   says what to hash (`hashed()`, equal for equal keys) */
template <typename Key> struct hash {
    uint32_t operator()(const Key &key) const
    {
        if constexpr (std::is_pointer_v<Key>)
            return common::hash_u64(std::bit_cast<uintptr_t>(key));
        else if constexpr (requires { key.hashed(); })
            return common::hash_u64(key.hashed());
        else
            return common::hash_u64(static_cast<uint64_t>(key));
    }
};

/* std::equal_to, whose header has std::function too */
template <typename Key> struct equal_to {
    constexpr bool operator()(const Key &a, const Key &b) const
    {
        return a == b;
    }
};

/* a string as a key: its bytes stay the caller's, its hash is taken once */
struct StringKey {
    const char *text;
    uint32_t length;
    uint32_t hash;
    friend bool operator==(const StringKey &a, const StringKey &b)
    {
        return a.hash == b.hash && a.length == b.length &&
               !memcmp(a.text, b.text, a.length);
    }
};
template <> struct hash<StringKey> {
    uint32_t operator()(const StringKey &key) const
    {
        return key.hash;
    }
};
inline StringKey string_key(const char *text, uint32_t length)
{
    return {.text = text,
            .length = length,
            .hash = common::hash_bytes(text, length)};
}

/*
 * What the tables share: the slots, the probe and the growth.  Slot says
 * whether it is taken (`taken(generation)`, false for zero bytes) and its
 * hash (`hashed()`).  A slot is taken when its generation is the table's, so
 * a new generation empties the table; a Slot without one ignores it.
 */
[[noreturn]] void hack_table_full();
template <typename Slot, typename Allocator> class ProbeTable
{
    static_assert(std::is_trivially_copyable_v<Slot>);

  public:
    using size_type = uint32_t;
    using allocator_type = Allocator;

    ProbeTable() = default;
    explicit ProbeTable(Allocator from) : memory(from)
    {
    }
    /* HACK: threads insert under a lock of the table's own and others read
       meanwhile: an entry is whole before it is taken, and nothing moves */
    void hack_share(bool on) { hack_shared = on; }
    struct HackHold {
        ProbeTable *of;
        explicit HackHold(ProbeTable *t) : of(t->hack_shared ? t : nullptr)
        {
            if (of)
                while (std::atomic_ref(of->hack_word).exchange(1, std::memory_order_acquire))
                    while (std::atomic_ref(of->hack_word).load(std::memory_order_relaxed))
                        __builtin_ia32_pause();
        }
        ~HackHold() { if (of) std::atomic_ref(of->hack_word).store(0, std::memory_order_release); }
        HackHold(const HackHold &) = delete;
        HackHold &operator=(const HackHold &) = delete;
    };
    uint32_t size() const
    {
        return used;
    }
    bool empty() const
    {
        return !used;
    }
    /* the slots there are */
    uint32_t bucket_count() const
    {
        return slot_count;
    }
    static constexpr size_t slot_size()
    {
        return sizeof(Slot);
    }
    /* room for n entries in all without growing */
    void reserve(uint32_t n)
    {
        uint64_t wanted = first_slots;
        while (uint64_t{n} * 4 > wanted * 3)
            wanted *= 2;
        if (wanted > slot_count)
            rehash(wanted);
    }
    void clear()
    {
        used = 0;
        if (Slot::has_generation && generation != UINT32_MAX) {
            generation++;
            slot_count = std::min(slot_count, cleared_slots);
            return;
        }
        generation = 1;
        if (allocated)
            memset(static_cast<void *>(slots), 0, sizeof(Slot) * allocated);
    }
    void release()
    {
        memory_release(memory, slots, allocated);
        slots = nullptr;
        slot_count = allocated = used = generation = 0;
    }
    /* the entries of `other`, a copy, in place of its own */
    void clone_from(const ProbeTable &other)
    {
        if (this == &other)
            return;
        release();
        if (other.empty())
            return;
        size_t bytes = size_t{other.slot_count} * sizeof(Slot);
        slots = static_cast<Slot *>(memory.allocate_zeroed(bytes));
        memcpy(static_cast<void *>(slots), other.slots, bytes);
        slot_count = allocated = other.slot_count;
        used = other.used;
        generation = other.generation;
    }
    /* the slots' memory was moved with what holds it (a snapshot's heap):
       `moved` gives the new address of the old; the next slots come from
       `from` */
    template <typename Moved> void relocate(Moved moved, Allocator from)
    {
        memory = from;
        slots = moved(slots);
    }

  protected:
    static constexpr uint32_t first_slots = 16;
    /* a cleared table uses this many of its slots until it grows again: the
       few entries of a small function after a large one stay close together */
    static constexpr uint32_t cleared_slots = 256;

    /* the slot `same` accepts among those of the hash, or null */
    template <typename Same> Slot *lookup(uint32_t hash, Same same) const
    {
        if (!slot_count)
            return nullptr;
        Slot *slot = probe(hash, same);
        if (slot->taken(generation))
            return slot;
        return nullptr;
    }
    /* ... or the free one a new entry takes; the caller fills it and counts it */
    template <typename Same> Slot *place(uint32_t hash, Same same)
    {
        if (slot_count) {
            Slot *slot = probe(hash, same);
            if (slot->taken(generation) || has_room())
                return slot;
        }
        if (hack_shared)
            hack_table_full();
        rehash(uint64_t{slot_count} * 2);
        return probe(hash, [](const Slot &) { return false; });
    }

    /* a taken slot freed: the entries after it that a search would then miss
       move up */
    void remove(Slot *slot)
    {
        uint32_t mask = slot_count - 1;
        auto hole = static_cast<uint32_t>(slot - slots);
        for (uint32_t at = (hole + 1) & mask; slots[at].taken(generation);
             at = (at + 1) & mask) {
            uint32_t home = slots[at].hashed() & mask;
            if (((at - home) & mask) >= ((at - hole) & mask)) {
                slots[hole] = slots[at];
                hole = at;
            }
        }
        slots[hole].vacate();
        used--;
    }

    VNO_UNIQUE_ADDRESS Allocator memory{};
    Slot *slots = nullptr;
    uint32_t slot_count = 0; /* a power of two, or 0 */
    uint32_t allocated = 0;  /* at least slot_count */
    uint32_t used = 0;
    uint32_t generation = 0;
    alignas(4) uint32_t hack_word = 0;
    bool hack_shared = false;

  private:
    bool has_room() const
    {
        return (uint64_t{used} + 1) * 4 <= uint64_t{slot_count} * 3;
    }
    /* (a quarter of the slots is free: a free one ends each search) */
    template <typename Same> Slot *probe(uint32_t hash, Same same) const
    {
        uint32_t mask = slot_count - 1;
        uint32_t at = hash & mask;
        while (slots[at].taken(generation) && !same(slots[at]))
            at = (at + 1) & mask;
        return &slots[at];
    }
    [[gnu::noinline]] void rehash(uint64_t wanted)
    {
        wanted = std::max<uint64_t>(wanted, first_slots);
        if (wanted > uint32_t{1} << 31)
            common::out_of_memory();
        if (wanted <= allocated) {
            spread(static_cast<uint32_t>(wanted));
            return;
        }
        Slot *old = slots;
        uint32_t old_count = slot_count, old_generation = generation;
        uint32_t old_allocated = allocated;

        slots = static_cast<Slot *>(
            memory.allocate_zeroed(static_cast<size_t>(wanted) * sizeof(Slot)));
        slot_count = allocated = static_cast<uint32_t>(wanted);
        generation = 1;
        for (uint32_t i = 0; i < old_count; i++) {
            if (!old[i].taken(old_generation))
                continue;
            Slot *slot =
                probe(old[i].hashed(), [](const Slot &) { return false; });
            *slot = old[i];
            slot->take(generation);
        }
        if (old)
            memory_release(memory, old, old_allocated);
    }
    /* the entries over the first `wanted` slots of the memory there is: each
       goes where the new generation has a free slot, and one of the old that it
       meets there is the next to move */
    void spread(uint32_t wanted)
    {
        uint32_t old_count = slot_count, old_generation = generation;

        if (generation == UINT32_MAX) {
            release_generations(old_count);
            old_generation = 1;
        }
        generation = old_generation + 1;
        slot_count = wanted;
        for (uint32_t i = 0; i < old_count; i++) {
            if (!slots[i].taken(old_generation))
                continue;
            Slot moved = slots[i];
            slots[i].take(0);
            for (bool more = true; more;) {
                Slot *slot =
                    probe(moved.hashed(), [](const Slot &) { return false; });
                more = slot->taken(old_generation);
                Slot displaced = *slot;
                *slot = moved;
                slot->take(generation);
                moved = displaced;
            }
        }
    }
    /* the generations start again: 1 for the entries of the first `count`
       slots, 0 for all else */
    void release_generations(uint32_t count)
    {
        for (uint32_t i = 0; i < allocated; i++)
            slots[i].take(
                static_cast<uint32_t>(i < count && slots[i].taken(generation)));
    }
};

/* ---- maps and sets ---- */

/* (`value()`: what an iterator gives of the slot) */
template <typename Key, typename Value, typename Hasher> struct MapSlot {
    static constexpr bool has_generation = true;
    Key first;
    uint32_t generation;
    Value second;
    bool taken(uint32_t current) const
    {
        return generation == current;
    }
    void take(uint32_t current)
    {
        generation = current;
    }
    void vacate()
    {
        generation = 0;
    }
    uint32_t hashed() const
    {
        return Hasher()(first);
    }
    MapSlot &value()
    {
        return *this;
    }
    const MapSlot &value() const
    {
        return *this;
    }
};

template <typename Key, typename Hasher> struct SetSlot {
    static constexpr bool has_generation = true;
    Key first;
    uint32_t generation;
    bool taken(uint32_t current) const
    {
        return generation == current;
    }
    void take(uint32_t current)
    {
        generation = current;
    }
    void vacate()
    {
        generation = 0;
    }
    uint32_t hashed() const
    {
        return Hasher()(first);
    }
    const Key &value() const
    {
        return first;
    }
};

/* over the taken slots */
template <typename Slot> class TableIterator
{
  public:
    TableIterator(Slot *first, Slot *last, uint32_t current)
        : at(first), end(last), generation(current)
    {
    }
    auto &operator*() const
    {
        return at->value();
    }
    auto *operator->() const
    {
        return &at->value();
    }
    TableIterator &operator++()
    {
        ++at;
        skip();
        return *this;
    }
    bool operator==(const TableIterator &o) const
    {
        return at == o.at;
    }
    void skip()
    {
        while (at != end && !at->taken(generation))
            ++at;
    }

  private:
    Slot *at, *end;
    uint32_t generation;
};

template <typename Slot, typename Key, typename Hasher, typename KeyEqual,
          typename Allocator>
class KeyedTable : public ProbeTable<Slot, Allocator>
{
    using Base = ProbeTable<Slot, Allocator>;

  public:
    using Base::Base;
    using key_type = Key;
    using hasher = Hasher;
    using key_equal = KeyEqual;
    using iterator = TableIterator<Slot>;
    using const_iterator = TableIterator<const Slot>;

    const_iterator begin() const
    {
        const_iterator i = iterator_at(this->slots);
        i.skip();
        return i;
    }
    const_iterator end() const
    {
        return iterator_at(this->slots + this->slot_count);
    }
    iterator begin()
    {
        iterator i = iterator_at(this->slots);
        i.skip();
        return i;
    }
    iterator end()
    {
        return iterator_at(this->slots + this->slot_count);
    }
    iterator find(const Key &key)
    {
        if (Slot *slot = slot_of(key))
            return iterator_at(slot);
        return end();
    }
    const_iterator find(const Key &key) const
    {
        if (const Slot *slot = slot_of(key))
            return iterator_at(slot);
        return end();
    }
    bool contains(const Key &key) const
    {
        return slot_of(key);
    }
    /* the entries erased: 1 or 0 */
    uint32_t erase(const Key &key)
    {
        Slot *slot = slot_of(key);
        if (!slot)
            return 0;
        this->remove(slot);
        return 1;
    }

  protected:
    Slot *slot_of(const Key &key) const
    {
        return this->lookup(Hasher()(key), [&](const Slot &s) {
            return KeyEqual()(s.first, key);
        });
    }
    /* the key's slot, and whether it is new (its value not set) */
    /* (not a std::pair: what destructures one needs <utility> where the
       template is instantiated, and a module's importers may not have it) */
    struct MadeSlot {
        Slot *slot;
        bool added;
    };
    template <typename Fill> MadeSlot slot_made(const Key &key, Fill fill)
    {
        Key kept = key; /* (it may be in this table, which moves) */
        Slot *slot = this->place(Hasher()(kept), [&](const Slot &s) {
            return KeyEqual()(s.first, kept);
        });
        if (slot->taken(this->generation))
            return {slot, false};
        slot->first = kept;
        fill(*slot);
        std::atomic_signal_fence(std::memory_order_release);
        slot->take(this->generation);
        this->used++;
        return {slot, true};
    }
    iterator iterator_at(Slot *slot)
    {
        return {slot, this->slots + this->slot_count, this->generation};
    }
    const_iterator iterator_at(const Slot *slot) const
    {
        return {slot, this->slots + this->slot_count, this->generation};
    }
};

template <typename Key, typename Value, typename Hasher = hash<Key>,
          typename KeyEqual = equal_to<Key>, typename Allocator = HeapAllocator>
struct unordered_map : public KeyedTable<MapSlot<Key, Value, Hasher>, Key,
                                         Hasher, KeyEqual, Allocator> {
    using Base = KeyedTable<MapSlot<Key, Value, Hasher>, Key, Hasher, KeyEqual,
                            Allocator>;
    using Base::Base;
    using typename Base::iterator;
    using mapped_type = Value;
    using value_type = MapSlot<Key, Value, Hasher>;

    /* the key's entry, made with the value when there is none; whether it
       was made */
    std::pair<iterator, bool> try_emplace(const Key &key,
                                          const Value &value = Value())
    {
        Value kept = value; /* (it may be in this table, which moves) */
        typename Base::HackHold hold(this);
        auto [slot, added] = this->slot_made(key, [&](value_type &made) { made.second = kept; });
        return {this->iterator_at(slot), added};
    }
    std::pair<iterator, bool> insert_or_assign(const Key &key,
                                               const Value &value)
    {
        Value kept = value;
        typename Base::HackHold hold(this);
        auto [slot, added] = this->slot_made(key, [&](value_type &made) { made.second = kept; });
        slot->second = kept;
        return {this->iterator_at(slot), added};
    }
    /* the key's value, Value() when it is new */
    Value &operator[](const Key &key)
    {
        return try_emplace(key).first->second;
    }
};

template <typename Key, typename Hasher = hash<Key>,
          typename KeyEqual = equal_to<Key>, typename Allocator = HeapAllocator>
struct unordered_set : public KeyedTable<SetSlot<Key, Hasher>, Key, Hasher,
                                         KeyEqual, Allocator> {
    using Base =
        KeyedTable<SetSlot<Key, Hasher>, Key, Hasher, KeyEqual, Allocator>;
    using Base::Base;
    using typename Base::iterator;
    using value_type = Key;

    /* the key's entry; whether it was not there before */
    std::pair<iterator, bool> insert(const Key &key)
    {
        typename Base::HackHold hold(this);
        auto [slot, added] = this->slot_made(key, [](auto &) {});
        return {this->iterator_at(slot), added};
    }
};

/* ---- indexes ---- */

inline constexpr uint32_t no_index = UINT32_MAX;

/* what try_emplace found: the entry's index, and whether it is the new one */
struct IndexResult {
    uint32_t index;
    bool added;
};

struct IndexSlot {
    static constexpr bool has_generation = false;
    uint32_t hash;
    uint32_t next; /* the index + 1; 0: free */
    void set(uint32_t hash_, uint32_t index, uint32_t)
    {
        hash = hash_;
        std::atomic_signal_fence(std::memory_order_release);
        next = index + 1;
    }
    bool taken(uint32_t) const
    {
        return next;
    }
    void take(uint32_t)
    {
    }
    void vacate()
    {
        next = 0;
    }
    uint32_t hashed() const
    {
        return hash;
    }
    uint32_t index() const
    {
        return next - 1;
    }
};

struct ClearableIndexSlot {
    static constexpr bool has_generation = true;
    uint32_t hash;
    uint32_t held;
    uint32_t generation;
    void set(uint32_t hash_, uint32_t index, uint32_t current)
    {
        hash = hash_;
        held = index;
        generation = current;
    }
    bool taken(uint32_t current) const
    {
        return generation == current;
    }
    void take(uint32_t current)
    {
        generation = current;
    }
    void vacate()
    {
        generation = 0;
    }
    uint32_t hashed() const
    {
        return hash;
    }
    uint32_t index() const
    {
        return held;
    }
};

/* The hash's low bits choose the slot: hash_u64 or hash_bytes, or one of them
   over a weaker hash.  The slots keep it, so growing asks nothing of the
   caller, and `same(index)` is asked only of entries whose hash is equal.
   Indexes are below UINT32_MAX. */
template <typename Slot, typename Allocator = HeapAllocator>
class BasicHashIndex : public ProbeTable<Slot, Allocator>
{
    using Base = ProbeTable<Slot, Allocator>;

  public:
    using Base::Base;

    /* the index with this hash that `same` accepts, or no_index */
    template <typename Same> uint32_t find(uint32_t hash, Same same) const
    {
        if (const Slot *slot = this->lookup(hash, matching(hash, same)))
            return slot->index();
        return no_index;
    }
    /* that index, or `index`, which has the hash from now on */
    template <typename Same>
    IndexResult try_emplace(uint32_t hash, uint32_t index, Same same)
    {
        typename Base::HackHold hold(this);
        Slot *slot = this->place(hash, matching(hash, same));
        if (slot->taken(this->generation))
            return {.index = slot->index(), .added = false};
        slot->set(hash, index, this->generation);
        this->used++;
        return {.index = index, .added = true};
    }
    /* `index` entered; the caller knows that no equal entry is */
    void insert(uint32_t hash, uint32_t index)
    {
        try_emplace(hash, index, [](uint32_t) { return false; });
    }

    /* `now` in place of `index`, which has the hash */
    void replace(uint32_t hash, uint32_t index, uint32_t now)
    {
        entry(hash, index)->set(hash, now, this->generation);
    }
    /* `index`, which has the hash, taken out */
    void erase(uint32_t hash, uint32_t index)
    {
        this->remove(entry(hash, index));
    }

  private:
    Slot *entry(uint32_t hash, uint32_t index)
    {
        auto same = [index](uint32_t held) { return held == index; };
        Slot *slot = this->lookup(hash, matching(hash, same));
        if (!slot)
            VBUG("an index that is not in its HashIndex");
        return slot;
    }
    template <typename Same> static auto matching(uint32_t hash, Same &same)
    {
        return [hash, &same](const Slot &slot) {
            return slot.hash == hash && same(slot.index());
        };
    }
};

using HashIndex = BasicHashIndex<IndexSlot>;
using ClearableHashIndex = BasicHashIndex<ClearableIndexSlot>;

/* N slots (a power of two) for fewer than N entries, of which only the index is
   kept: `same` is asked of every entry met */
template <size_t N, typename Entry = uint16_t> class FixedHashIndex
{
    static_assert(N && !(N & (N - 1)));

  public:
    constexpr void insert(uint32_t hash, uint32_t index)
    {
        /* (one slot stays free, which ends each search) */
        if (++used >= N || index >= std::numeric_limits<Entry>::max())
            VBUG("a FixedHashIndex is full");
        size_t at = hash & (N - 1);
        while (slots[at])
            at = (at + 1) & (N - 1);
        slots[at] = static_cast<Entry>(index + 1);
    }
    template <typename Same>
    constexpr uint32_t find(uint32_t hash, Same same) const
    {
        for (size_t at = hash & (N - 1); slots[at]; at = (at + 1) & (N - 1))
            if (same(uint32_t{slots[at]} - 1))
                return uint32_t{slots[at]} - 1;
        return no_index;
    }

  private:
    std::array<Entry, N> slots{};
    size_t used = 0;
};

/* ---- shared between threads ---- */

/*
 * The entry `same` accepts in a table of 1 << bits pointers, all null at first,
 * that threads read and add to at once: from the hash's high bits on, `limit`
 * slots at most.  Without one, what `make()` returns is published in the first
 * free slot; it is asked once at most, and may return null to add nothing.  Null
 * when there is no entry and none was published: make declined, or the slots
 * are taken.  A published entry is never removed, nor may what `same` reads of
 * it change.
 */
template <typename T, typename Same, typename Make>
T *atomic_table_get(std::atomic<T *> *slots, uint32_t bits, uint64_t hash,
                    uint32_t limit, Same same, Make make)
{
    T *mine = nullptr;
    uint32_t mask = (uint32_t{1} << bits) - 1;
    auto at = static_cast<uint32_t>(hash >> (64 - bits));

    for (uint32_t k = 0; k < limit; k++, at = (at + 1) & mask) {
        T *entry = slots[at].load(std::memory_order_acquire);
        if (!entry) {
            if (!mine)
                mine = make();
            if (!mine)
                return nullptr;
            if (slots[at].compare_exchange_strong(entry, mine,
                                                  std::memory_order_acq_rel,
                                                  std::memory_order_acquire))
                return mine;
        }
        /* (another thread's, when it was free a moment ago) */
        if (same(entry))
            return entry;
    }
    return nullptr;
}

} // namespace common
#endif

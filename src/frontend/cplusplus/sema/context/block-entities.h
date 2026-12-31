/*
 * block-entities.h: entities of blocks in the order they came, walked by
 * the function whose block they are in: a symbol numbers a local class or
 * static variable among those of its function alone.
 */
#pragma once

namespace cplusplus::sema
{

template <typename Record> class BlockEntities
{
  public:
    /* (none: a block of no function, a statement expression's of a
       namespace) */
    void append(Optional<Function> function, const Record &record)
    {
        HackLock hack;
        records.append({.function = number_of(function), .record = record});
        chains.update(records, function_of);
    }

    class Iterator
    {
      public:
        Iterator(const BlockEntities &home, uint32_t at) : home(&home), at(at)
        {
        }
        const Record &operator*() const
        {
            return home->records[at - 1].record;
        }
        Iterator &operator++()
        {
            at = home->chains.after(at);
            return *this;
        }
        friend bool operator==(Iterator a, std::default_sentinel_t)
        {
            return a.at == 0;
        }

      private:
        const BlockEntities *home;
        /* the record's position plus one, 0 at the end */
        uint32_t at;
    };
    class Walk
    {
      public:
        explicit Walk(Iterator first) : first(first)
        {
        }
        Iterator begin() const
        {
            return first;
        }
        static std::default_sentinel_t end()
        {
            return {};
        }

      private:
        Iterator first;
    };
    /* those of `function`, in order */
    Walk of(Optional<Function> function) const
    {
        return Walk(Iterator(*this, chains.first(number_of(function))));
    }

    void hack_reserve() { records.reserve(records.size() + (1u << 18)); chains.hack_reserve(); }

  private:
    struct Entry {
        uint32_t function = 0;
        Record record;
    };
    static uint32_t number_of(Optional<Function> function)
    {
        if (!function)
            return 0;
        return function->index().hashed();
    }
    static uint32_t function_of(const Entry &entry)
    {
        return entry.function;
    }
    OwnedArray<Entry> records;
    RecordChains chains;
};

} // namespace cplusplus::sema

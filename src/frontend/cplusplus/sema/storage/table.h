/*
 * table.h: one of storage's tables (doc/PLAN-sema.md): records appended in
 * order, read by the typed index append gave (index.h), never by an integer.
 */
#pragma once
#include "hack-threads.h"

namespace cplusplus::sema
{

template <typename I, typename Record> class Table
{
  public:
    I append(const Record &record)
    {
        if (hack_segment) [[unlikely]] {
            uint32_t &at = hack_at[hack_segment].at;
            if (at == hack_base + static_cast<uint32_t>(hack_segment) * hack_span)
                hack_give_up("a table's segment is full");
            records.data()[at] = record;
            std::atomic_signal_fence(std::memory_order_release);
            return I::at(at++);
        }
        records.append(record);
        return I::at(records.size() - 1);
    }
    Record &operator[](I i)
    {
        return records[i.row()];
    }
    const Record &operator[](I i) const
    {
        return records[i.row()];
    }
    /* element i of the count records made together from first on */
    const Record &element(I first, uint32_t count, uint32_t i) const
    {
        check_element(i < count);
        return records[size_t{first.row()} + i];
    }
    /* the index the next record will have: where a run made from here on
       starts */
    I next() const
    {
        return I::at(size());
    }
    /* the index of the record made after the one at i (next()'s, after the
       last): a walk of what was made since one */
    I following(I i) const
    {
        return I::at(i.position() + 1);
    }
    uint32_t size() const
    {
        if (hack_segment) [[unlikely]]
            return hack_at[hack_segment].at;
        return records.size();
    }
    /* the index that was hashed() to the number, for who was told that */
    I told(uint32_t number) const
    {
        check_element(number - 1 < records.size());
        const I index = I::at(number - 1);
        check_element(index.hashed() == number);
        return index;
    }
    /* the records there is room for (-fcxx-analysis-statistics) */
    uint32_t room() const
    {
        return records.room();
    }
    /* the records from first on dropped (a run made last, given up) */
    void truncate(I first)
    {
        if (hack_segment) [[unlikely]] {
            hack_at[hack_segment].at = first.position();
            return;
        }
        records.resize(first.position());
    }
    void hack_reserve(size_t n)
    {
        records.reserve(n);
    }
    /* each of `width` threads appends to a segment of its own: records do not
       move, and a thread's runs stay together.  What a segment leaves is
       zero until hack_join, and a hole after it */
    void hack_split(int width)
    {
        if (!hack_at)
            hack_at = static_cast<HackAt *>(heap_calloc(hack_most + 1, sizeof(HackAt)));
        hack_base = records.size();
        hack_span = (records.room() - hack_base) / static_cast<uint32_t>(width);
        if (hack_span > hack_span_most)
            hack_span = hack_span_most;
        for (int i = 0; i < width; i++)
            hack_at[i + 1].at = hack_base + static_cast<uint32_t>(i) * hack_span;
        hack_width_split = width;
        records.hack_extend(hack_base + static_cast<uint32_t>(width) * hack_span);
    }
    void hack_join()
    {
        uint32_t end = hack_base;
        for (int i = 0; i < hack_width_split; i++)
            if (hack_at[i + 1].at != hack_base + static_cast<uint32_t>(i) * hack_span)
                end = hack_at[i + 1].at;
        records.hack_extend(end);
    }
    /* whether two rows are of different segments: their order says nothing */
    bool hack_apart(I a, I b) const
    {
        if (!hack_width_split || a.position() < hack_base || b.position() < hack_base)
            return false;
        return (a.position() - hack_base) / hack_span != (b.position() - hack_base) / hack_span;
    }
    template <typename F> void hack_each(F f) const
    {
        for (uint32_t i = hack_past_hole(0); i < records.size(); i = hack_past_hole(i + 1))
            f(records.data()[i]);
    }
    /* a row in what a segment left: the first after it */
    uint32_t hack_past_hole(uint32_t row) const
    {
        if (!hack_width_split || row < hack_base)
            return row;
        const uint32_t in = (row - hack_base) / hack_span;
        if (static_cast<int>(in) >= hack_width_split || row < hack_at[in + 1].at)
            return row;
        uint32_t next = hack_base + (in + 1) * hack_span;
        if (static_cast<int>(in) + 1 >= hack_width_split || next >= records.size())
            return records.size();
        return hack_past_hole(next);
    }
    void clear()
    {
        records.resize(0);
    }
    /* as a map: a record (all its bytes zero: none) for every index below
       next's, the ones kept */
    void resize_zeroed(I end)
    {
        records.resize_zeroed(end.position());
    }

    /* the records of a run made together (a list's elements), in place:
       for a walk that appends nothing to this table */
    std::ranges::subrange<Record *> run(I first, uint32_t count)
    {
        check_element(first.position() + count <= records.size());
        Record *at = records.data() + first.position();
        return {at, at + count};
    }
    std::ranges::subrange<const Record *> run(I first, uint32_t count) const
    {
        check_element(first.position() + count <= records.size());
        const Record *at = records.data() + first.position();
        return {at, at + count};
    }

    /* every record's index, in order, of the records there are when a walk
       starts */
    class Indexes
    {
      public:
        class Iterator
        {
          public:
            explicit Iterator(uint32_t at) : at(at)
            {
            }
            I operator*() const
            {
                return I::at(at);
            }
            Iterator &operator++()
            {
                at++;
                return *this;
            }
            friend bool operator==(Iterator, Iterator) = default;

          private:
            uint32_t at;
        };
        explicit Indexes(uint32_t count) : count(count)
        {
        }
        Iterator begin() const
        {
            return Iterator(0);
        }
        Iterator end() const
        {
            return Iterator(count);
        }

      private:
        uint32_t count;
    };
    Indexes indexes() const
    {
        return Indexes(records.size());
    }

    /* every record, in order (a table read as a whole) */
    Record *begin()
    {
        return records.data();
    }
    Record *end()
    {
        return records.data() + size();
    }
    const Record *begin() const
    {
        return records.data();
    }
    const Record *end() const
    {
        return records.data() + size();
    }

  private:
    struct alignas(64) HackAt { uint32_t at; };
    static constexpr uint32_t hack_span_most = 1u << 21;
    HackAt *hack_at = nullptr;
    uint32_t hack_base = 0, hack_span = 0;
    int hack_width_split = 0;
    OwnedArray<Record> records;
};

/* a list's elements (index.h's Run) */
template <typename Element> using List = Table<ListIndex<Element>, Element>;

} // namespace cplusplus::sema

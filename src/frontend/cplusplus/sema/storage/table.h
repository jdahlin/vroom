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
        return I::at(records.size());
    }
    /* the index of the record made after the one at i (next()'s, after the
       last): a walk of what was made since one */
    I following(I i) const
    {
        return I::at(i.position() + 1);
    }
    uint32_t size() const
    {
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
        records.resize(first.position());
    }
    void hack_reserve(size_t n)
    {
        records.reserve(n);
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
        return records.data() + records.size();
    }
    const Record *begin() const
    {
        return records.data();
    }
    const Record *end() const
    {
        return records.data() + records.size();
    }

  private:
    OwnedArray<Record> records;
};

/* a list's elements (index.h's Run) */
template <typename Element> using List = Table<ListIndex<Element>, Element>;

} // namespace cplusplus::sema

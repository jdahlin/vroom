/*
 * table.h: one of storage's tables (doc/PLAN-sema2.md): records appended in
 * order, read by the typed index append gave (index.h), never by an integer.
 */
#pragma once

#include "../model/index.h"
#include "frontend/cplusplus/owned.h"

namespace cplusplus::sema2
{

template <typename I, typename Record> class Table
{
  public:
    I append(const Record &record)
    {
        uint32_t room = records.room();
        records.append(record);
        if (records.room() != room)
            moves++;
        return I::at(records.size() - 1);
    }
    Record &operator[](I i)
    {
        return records[i.position()];
    }
    const Record &operator[](I i) const
    {
        return records[i.position()];
    }
    /* the index the next record will have: where a run made from here on
       starts */
    I next() const
    {
        return I::at(records.size());
    }
    uint32_t size() const
    {
        return records.size();
    }
    /* what -fcxx-sema2-statistics reports (statistics.cpp): the records there
       is room for, and how often an append grew the table (an allocation) */
    uint32_t room() const
    {
        return records.room();
    }
    uint32_t grown() const
    {
        return moves;
    }
    /* the records from first on dropped (a run made last, given up) */
    void truncate(I first)
    {
        records.resize(first.position());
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

  private:
    OwnedArray<Record> records;
    uint32_t moves = 0;
};

/* a list's elements (index.h's Run) */
template <typename Element> using List = Table<ListIndex<Element>, Element>;

} // namespace cplusplus::sema2

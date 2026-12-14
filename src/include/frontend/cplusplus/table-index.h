/* table-index.h: the typed index into one of the front end's tables. */
#ifndef VCC_CPLUSPLUS_TABLE_INDEX_H
#define VCC_CPLUSPLUS_TABLE_INDEX_H

#include <stddef.h>
#include <stdint.h>
#include "common/fail.h"

namespace cplusplus
{

/* The literal 0 is the one int an index converts from.  Any other int stops
   the program here; in a constant expression it is a compile error, because
   this function is not constexpr. */
[[noreturn]] inline void literal_zero_required()
{
    VBUG("an index made from an int that is not the literal 0");
}

/*
 * The index of a record in one of the front end's tables, a type of its own
 * for each table (Tag): indexes of different tables, and plain integers, do
 * not convert to it or from it without saying so (T(i), t.index()).
 * The literal 0 is the one integer that converts: as in ast::node, it makes
 * index 0, which a condition reads as false.
 */
template <typename Tag> class TableIndex
{
  public:
    constexpr TableIndex() = default;
    constexpr TableIndex(int zero)
    {
        if (zero != 0)
            literal_zero_required();
    }
    explicit constexpr TableIndex(uint32_t index) : value(index)
    {
    }
    constexpr uint32_t index() const
    {
        return value;
    }
    explicit constexpr operator bool() const
    {
        return value != 0;
    }
    friend constexpr bool operator==(TableIndex, TableIndex) = default;
    /* records are made in order: indexes of one table compare, step to the
       next record and take an offset within a run of records */
    friend constexpr bool operator<(TableIndex a, TableIndex b)
    {
        return a.value < b.value;
    }
    friend constexpr bool operator<=(TableIndex a, TableIndex b)
    {
        return a.value <= b.value;
    }
    friend constexpr bool operator>(TableIndex a, TableIndex b)
    {
        return a.value > b.value;
    }
    friend constexpr bool operator>=(TableIndex a, TableIndex b)
    {
        return a.value >= b.value;
    }
    constexpr TableIndex &operator++()
    {
        value++;
        return *this;
    }
    constexpr TableIndex operator++(int)
    {
        TableIndex old = *this;
        value++;
        return old;
    }
    friend constexpr TableIndex operator-(TableIndex i, uint32_t offset)
    {
        return TableIndex(i.value - offset);
    }
    friend constexpr uint32_t operator-(TableIndex a, TableIndex b)
    {
        return a.value - b.value;
    }
    constexpr TableIndex &operator--()
    {
        value--;
        return *this;
    }
    constexpr TableIndex operator--(int)
    {
        TableIndex old = *this;
        value--;
        return old;
    }
    constexpr TableIndex &operator-=(uint32_t offset)
    {
        value -= offset;
        return *this;
    }
    constexpr TableIndex &operator+=(uint32_t offset)
    {
        value += offset;
        return *this;
    }
    friend constexpr TableIndex operator+(TableIndex i, uint32_t offset)
    {
        return TableIndex(i.value + offset);
    }

  private:
    uint32_t value = 0;
};

template <typename Tag> constexpr size_t table_slot(TableIndex<Tag> i)
{
    return i.index();
}

/*
 * A record of one of the front end's append-only tables, or none: the
 * record's index plus one, so that 0 is none, as a type of its own for each
 * table.  record_table (owned.h) takes it as a subscript.
 */
template <typename Tag> class RecordRef
{
  public:
    constexpr RecordRef() = default;
    constexpr RecordRef(int zero)
    {
        if (zero != 0)
            literal_zero_required();
    }
    /* the record at index (0-based) */
    static constexpr RecordRef at(size_t index)
    {
        return from_number(static_cast<uint32_t>(index + 1));
    }
    /* from number(), as a word that holds it gives it back */
    static constexpr RecordRef from_number(uint32_t number)
    {
        RecordRef r;
        r.value = number;
        return r;
    }
    constexpr uint32_t number() const
    {
        return value;
    }
    /* the record's index in its table; not of none */
    constexpr uint32_t index() const
    {
        return value - 1;
    }
    explicit constexpr operator bool() const
    {
        return value != 0;
    }
    friend constexpr bool operator==(RecordRef, RecordRef) = default;

  private:
    uint32_t value = 0;
};

/* a chain's key (record_chains) */
template <typename Tag> constexpr size_t table_slot(RecordRef<Tag> r)
{
    return r.number();
}

using TemplateRef = RecordRef<struct FunctionTemplateTag>;
using InstantiationRef = RecordRef<struct InstantiationTag>;

} // namespace cplusplus

#endif

#ifndef VCC_COMMON_INDEXED_TABLE_H
#define VCC_COMMON_INDEXED_TABLE_H
/*
 * A table written by index, which C99 spells `[KEY] = value` and MSVC does not
 * accept in C++:
 *
 *   static constexpr auto names = common::indexed_table<const char *, Count>({
 *       {KeyA, "a"}, {KeyB, "b"}, {First, Last, "range"}});
 *
 * Elements nobody names are value-initialised; an index past the end is an
 * error at compile time (the table is constexpr).
 */
#include <array>
#include <cstddef>
#include <initializer_list>
#include <type_traits>

namespace common
{

template <class T> struct TableEntry {
    size_t first;
    size_t last;
    T value;
    constexpr TableEntry(size_t index, T v)
        : first(index), last(index), value(v)
    {
    }
    constexpr TableEntry(size_t from, size_t to, T v)
        : first(from), last(to), value(v)
    {
    }
    /* an enum class's enumerator */
    template <class E>
        requires std::is_enum_v<E>
    constexpr TableEntry(E index, T v)
        : first(static_cast<size_t>(index)), last(static_cast<size_t>(index)),
          value(v)
    {
    }
    template <class E>
        requires std::is_enum_v<E>
    constexpr TableEntry(E from, E to, T v)
        : TableEntry(static_cast<size_t>(from), static_cast<size_t>(to), v)
    {
    }
};

/* std::array that any integer or enumerator indexes, and that converts to a
   pointer through data() */
template <class T, size_t N> struct IndexedTable {
    std::array<T, N> items{};
    template <class I> constexpr const T &operator[](I i) const
    {
        return items[static_cast<size_t>(i)];
    }
    template <class I> constexpr T &operator[](I i)
    {
        return items[static_cast<size_t>(i)];
    }
    constexpr const T *data() const
    {
        return items.data();
    }
    constexpr T *data()
    {
        return items.data();
    }
    constexpr size_t size() const
    {
        return N;
    }
    constexpr auto begin() const
    {
        return items.begin();
    }
    constexpr auto end() const
    {
        return items.end();
    }
    constexpr auto begin()
    {
        return items.begin();
    }
    constexpr auto end()
    {
        return items.end();
    }
};

template <class T, size_t N>
constexpr IndexedTable<T, N>
indexed_table(std::initializer_list<TableEntry<T>> entries)
{
    IndexedTable<T, N> table{};
    for (const TableEntry<T> &e : entries)
        for (size_t i = e.first; i <= e.last; i++)
            table.items[i] = e.value;
    return table;
}

} // namespace common
#endif

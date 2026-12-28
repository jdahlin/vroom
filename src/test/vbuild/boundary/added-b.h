#ifndef ADDED_B_H
#define ADDED_B_H
#include "added-inner.h"
#define ADDED_B_LIMIT 9
// (declared again by added-second.h, as va_list by two system headers)
typedef int added_twice;
namespace b
{
inline int thrice(int x)
{
    return 3 * x;
}
// What a unit that does not include this file must not emit: an inline
// explicit specialization and an inline variable, neither used.
template <class T> int pick(T)
{
    return 0;
}
template <> inline int pick<int>(int x)
{
    return thrice(x);
}
struct Table {
    int first, second;
};
inline const Table table = {3 * 1, 3 * 2};
inline constexpr Table fixed = {1, 2};
} // namespace b
#endif

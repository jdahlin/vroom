// shared: the classes its operators take are known to the files before it, or
// convert from what a condition lets through; none of what the templates
// compare is one, or converts to one
#include "leaning-orders.h"
namespace orders
{
inline bool operator<(Nothing, Nothing)
{
    return false;
}
inline bool operator==(Nothing, Nothing)
{
    return true;
}
template <typename T> struct Position {
    T at;
};
template <typename T>
bool operator<(const Position<T> &a, const Position<T> &b)
{
    return a.at < b.at;
}
struct Code {
    template <typename T, typename If<IsCode<T>::value>::type = 0>
    Code(T) : value(0)
    {
    }
    int value;
};
inline bool operator<(const Code &a, const Code &b)
{
    return a.value < b.value;
}
} // namespace orders
bool own = orders::spans({3}, {4}) || orders::texts({3}, {4}) ||
           orders::before({3}) || orders::derived({{3}}, {{4}}) ||
           orders::keyed({3}, {4});

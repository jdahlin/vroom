// missed: a Derived is a Base<int>
#include "leaning-orders.h"
namespace orders
{
template <typename T> bool operator<(const Base<T> &a, const Base<T> &b)
{
    return a.value > b.value;
}
} // namespace orders
bool own = orders::spans({3}, {4}) || orders::texts({3}, {4}) ||
           orders::before({3}) || orders::derived({{3}}, {{4}}) ||
           orders::keyed({3}, {4});

// missed: a == b is b == a too ([over.match.oper]/3.4.4)
#include "leaning-orders.h"
namespace orders
{
template <typename T> bool operator==(const Key &a, const Span<T> &b)
{
    return a.value != b.count;
}
} // namespace orders
bool own = orders::spans({3}, {4}) || orders::texts({3}, {4}) ||
           orders::before({3}) || orders::derived({{3}}, {{4}}) ||
           orders::keyed({3}, {4});

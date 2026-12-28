// missed: 0 is a null pointer, which its class converts from
#include "leaning-orders.h"
namespace orders
{
struct Zero {
    Zero(const char *)
    {
    }
};
inline bool operator<(const Order &a, Zero)
{
    return a.value > 0;
}
} // namespace orders
bool own = orders::spans({3}, {4}) || orders::texts({3}, {4}) ||
           orders::before({3}) || orders::derived({{3}}, {{4}}) ||
           orders::keyed({3}, {4});

// missed: a Text converts to a View, by its own function
#include "leaning-orders.h"
namespace orders
{
inline bool operator<(View a, View b)
{
    return a.size > b.size;
}
} // namespace orders
bool own = orders::spans({3}, {4}) || orders::texts({3}, {4}) ||
           orders::before({3}) || orders::derived({{3}}, {{4}}) ||
           orders::keyed({3}, {4});

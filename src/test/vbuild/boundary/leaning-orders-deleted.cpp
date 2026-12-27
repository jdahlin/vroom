// missed: a deleted constructor makes the operator viable all the same
#include "leaning-orders.h"
namespace orders
{
struct Day {
    Day(const Text &) = delete;
};
inline bool operator<(const Day &, const Text &)
{
    return true;
}
} // namespace orders
bool own = orders::spans({3}, {4}) || orders::texts({3}, {4}) ||
           orders::before({3}) || orders::derived({{3}}, {{4}}) ||
           orders::keyed({3}, {4});

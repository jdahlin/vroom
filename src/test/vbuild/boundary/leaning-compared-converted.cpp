// missed: a Key converts to the class its operator takes, by that class's
// constructor
#include "leaning-compares.h"
namespace compares
{
struct Day {
    Day(const Key &key) : value(key.value)
    {
    }
    int value;
};
inline int operator-(const Key &a, const Day &b)
{
    return a.value - b.value;
}
} // namespace compares
int own = compares::kept(compares::Key{3}, compares::Key{4});

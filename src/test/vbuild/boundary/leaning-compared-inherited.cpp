// missed: ... by a constructor the class inherits
#include "leaning-compares.h"
namespace compares
{
struct Hour {
    Hour(const Key &key) : value(key.value)
    {
    }
    int value;
};
struct Day : Hour {
    using Hour::Hour;
};
inline int operator-(const Key &a, const Day &b)
{
    return a.value - b.value;
}
} // namespace compares
int own = compares::kept(compares::Key{3}, compares::Key{4});

// shared: the operators it declares take classes of its own, which nothing the
// template subtracts converts to
#include "leaning-compares.h"
namespace compares
{
struct Day {
    explicit Day(const Key &);
    int value;
};
inline int operator-(const Key &a, const Day &b)
{
    return a.value - b.value;
}
template <typename T> struct Span {
    T *first;
};
template <typename T> int operator-(const Span<T> &a, const Span<T> &b)
{
    return int(a.first - b.first);
}
} // namespace compares
int own = compares::kept(compares::Key{3}, compares::Key{4});

// missed: the condition lets a Span<int> through
#include "leaning-orders.h"
namespace orders
{
template <> struct IsCode<Span<int>> {
    static constexpr bool value = true;
};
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

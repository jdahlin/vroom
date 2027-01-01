// std::sort of numbers: one copy for every program.
#define _VXX_LIBRARY_SORT
#include <algorithm>

namespace std
{
inline namespace __v1
{

#define SORT(type)                                                             \
    void __sort(type *first, type *last) noexcept                              \
    {                                                                          \
        __v1::sort(first, last);                                               \
    }
_VXX_SORTED_TYPES(SORT)

} // namespace __v1
} // namespace std

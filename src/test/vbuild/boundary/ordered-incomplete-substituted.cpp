// missed: Shape is not defined here, so sizeof(T) is no type's size and the
// second function is called
#include "ordered-a.h"
template <typename T, int = sizeof(T)> constexpr int known(int)
{
    return 1;
}
template <typename T> constexpr int known(long)
{
    return 2;
}
int called()
{
    return known<Shape>(0);
}

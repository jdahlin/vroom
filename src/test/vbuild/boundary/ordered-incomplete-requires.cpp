// missed: ... and by a requires-expression
#include "ordered-a.h"
template <typename T> constexpr int known()
{
    if constexpr (requires { sizeof(T); })
        return 1;
    return 2;
}
int called()
{
    return known<Shape>();
}

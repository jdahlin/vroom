#ifndef ALTERED_BEYOND_BOXED_H
#define ALTERED_BEYOND_BOXED_H
#include "altered-beyond.h"
namespace around
{
struct Boxed : Box<int> {
    operator int() const
    {
        return 7;
    }
};
template <class T> int times_boxed(T c)
{
    return c * 3;
}
} // namespace around
#endif

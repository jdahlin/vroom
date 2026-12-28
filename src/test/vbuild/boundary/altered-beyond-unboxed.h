#ifndef ALTERED_BEYOND_UNBOXED_H
#define ALTERED_BEYOND_UNBOXED_H
#include "altered-beyond.h"
namespace around
{
struct Unboxed {
    operator int() const
    {
        return 7;
    }
};
template <class T> int times_unboxed(T c)
{
    return c * 3;
}
} // namespace around
#endif

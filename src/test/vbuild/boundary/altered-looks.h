#ifndef ALTERED_LOOKS_H
#define ALTERED_LOOKS_H
#include "altered-beyond.h"
namespace around
{
struct Mask {
    operator long() const
    {
        return 7;
    }
};
int operator-(Mask, Flag);
inline int differ(Mask m)
{
    return m - Flag::One;
}
struct Count {
    operator long() const
    {
        return 7;
    }
};
inline long add(Count c)
{
    return c + 'a';
}
} // namespace around
#endif

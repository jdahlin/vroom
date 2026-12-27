// The same without anything that altered-hides.h changes
#ifndef ALTERED_BEYOND_NEITHER_H
#define ALTERED_BEYOND_NEITHER_H
#include "altered-beyond.h"
namespace around
{
struct Plain {
};
int operator-(Plain, Plain);
int operator-(Plain, int);
inline int negate(Plain m)
{
    return m - 1;
}
} // namespace around
#endif

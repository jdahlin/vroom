#ifndef ADDED_A_H
#define ADDED_A_H
#include "added-inner.h"
namespace a
{
inline int twice(int x)
{
    return 2 * x;
}
inline int sum(inner::Pair p)
{
    return p.left + p.right;
}
} // namespace a
#endif

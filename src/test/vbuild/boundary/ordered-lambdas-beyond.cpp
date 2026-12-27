// shared: the variable's lambda is numbered before the one a call names early;
// a function of a file that is not included, in a namespace this file has,
// numbers neither
#include "ordered-beyond-first.h"
int (*numbered_first)(int) = [](int i) { return i * 3; };
template <typename F> __attribute__((noinline)) auto called(F f)
{
    return f(1);
}
int numbered_after()
{
    return called([](int i) { return i + 1; }) + numbered_first(2);
}

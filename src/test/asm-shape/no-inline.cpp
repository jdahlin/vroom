/* -fno-inline: calls stay calls, whatever the callee is; always_inline is
 * obeyed, and __NO_INLINE__ says so ([impl.clang]).
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O2
 * FLAGS: -std=c++20 -fno-inline
 * TEXT: _Z1fi: callq?\t_ZL6hiddeni
 * TEXT: _Z1fi: callq?\t_Z6sharedi
 * TEXT: _Z1fi: callq?\t_Z6globali
 * TEXT: _Z1fi: callq?\t_ZN1S6memberEi
 * TEXT: _Z1fi: callq?\t_Z9templatedIiET_S0_
 * NO-TEXT: _Z1fi: _ZL6alwaysi
 */
#ifndef __NO_INLINE__
#error "__NO_INLINE__"
#endif
static inline __attribute__((always_inline)) int always(int x)
{
    return x + 1;
}
static int hidden(int x)
{
    return x * 3;
}
inline int shared(int x)
{
    return x * 5;
}
int global(int x)
{
    return x * 7;
}
struct S {
    int member(int x)
    {
        return x * 9;
    }
};
template <class T> T templated(T x)
{
    return x * 11;
}
int f(int x)
{
    return always(x) + hidden(x) + shared(x) + global(x) + S().member(x) + templated(x);
}

/* -fno-inline: calls stay calls, whatever the callee is; always_inline is
 * obeyed, and __NO_INLINE__ says so ([impl.clang]).
 *
 * TARGET: aarch64-linux-gnu
 * LEVEL: -O2
 * FLAGS: -fno-inline-functions
 * TEXT: f: bl\thidden
 * TEXT: f: bl\tshared
 * TEXT: f: bl\tglobal
 * NO-TEXT: f: always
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
extern inline __attribute__((gnu_inline)) int shared(int x)
{
    return x * 5;
}
int global(int x)
{
    return x * 7;
}
int f(int x)
{
    return always(x) + hidden(x) + shared(x) + global(x);
}

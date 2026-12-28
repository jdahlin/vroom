/* -finline decides, whatever -f[no-]inline-functions says and in what order,
 * as clang's driver has it.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O2
 * FLAGS: -fno-inline -finline
 * WITHOUT: f: callq?
 */
#ifdef __NO_INLINE__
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

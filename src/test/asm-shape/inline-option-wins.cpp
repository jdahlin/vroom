/* -finline decides, whatever -f[no-]inline-functions says and in what order,
 * as clang's driver has it.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O2
 * FLAGS: -std=c++20 -finline -fno-inline-functions
 * WITHOUT: _Z1fi: callq?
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

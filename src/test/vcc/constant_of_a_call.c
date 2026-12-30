/* A function that asks __builtin_constant_p gets the answer of a call it makes, inlined first, as with gcc and clang:
   the call is not left for VIR's inliner, which comes after the answer. */
static int same(int a) { return a; }
static int next(int a) { return same(a) + 1; }
extern void abort(void);
volatile int unknown = 3;

int main(void)
{
#ifdef __OPTIMIZE__
    int a = same(1);
    float b = same(2);
    if (!__builtin_constant_p(a) || !__builtin_constant_p(b))
        abort();
    int c = same(unknown);
    if (__builtin_constant_p(c))
        abort();
    return next(a) - 2;
#else
    return next(1) - 2;
#endif
}

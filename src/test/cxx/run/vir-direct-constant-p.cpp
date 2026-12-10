// __builtin_constant_p of what the optimizer proves constant: a local
// that holds one value, an argument of an always_inline call, in a condition and as a value.  A volatile read or an
// operand with an effect answers no and is not evaluated.
static volatile unsigned source = 7;
static int effects;

__attribute__((noinline)) static int unknown(unsigned x)
{
    return __builtin_constant_p(x);
}
static inline __attribute__((always_inline)) int forced(int x)
{
    return __builtin_constant_p(x);
}
static inline __attribute__((always_inline)) int forced_sum(int x)
{
    return __builtin_constant_p(x + 1) && x == 4;
}
static inline __attribute__((always_inline)) int guarded(int x)
{
    if (__builtin_constant_p(x))
        return 100;
    return 200;
}

int main()
{
    unsigned a = 3, b = a * 7;
    double d = 4;
    int k = 6;
    volatile int v = 9;
    if (__builtin_constant_p(++effects) || effects)
        return 1;
    if (unknown(source) || __builtin_constant_p(source))
        return 2;
    if (forced(v) || forced_sum(v) || guarded(v) != 200)
        return 3;
#ifdef __OPTIMIZE__
    if (!__builtin_constant_p(b + 1) || !__builtin_constant_p(d) ||
        !__builtin_constant_p(k))
        return 4;
    if (!forced(3) || !forced_sum(4) || forced_sum(5) || guarded(3) != 100)
        return 5;
    if (__builtin_constant_p(k) ? 0 : 1)
        return 7;
    if ((effects++, __builtin_constant_p(k) ? 0 : 1))
        return 8;
    if (effects != 1)
        return 9;
#endif
    return 0;
}

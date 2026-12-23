/* cxx-run-flags: -std=c++20 -fsema2 */
/* cxx-run-requires: cpu=x86_64, os!=windows */
/* [ext:clang_builtin_functions]: the elementwise builtins of a long double in
   x87's format: instructions, or the C library's functions of long double */
static int failed;
static void check(int line, long double made, long double wanted)
{
    if (made != wanted && !failed)
        failed = line;
}
#define CHECK(made, wanted) check(__LINE__, made, wanted)
static long double square_root(long double x)
{
    return __builtin_elementwise_sqrt(x);
}
int main()
{
    volatile long double nine = 9, half = -2.5L, tiny = 0x1p-63L;
    CHECK(square_root(nine), 3);
    CHECK(__builtin_elementwise_abs(half), 2.5L);
    CHECK(__builtin_elementwise_abs(nine), 9);
    CHECK(__builtin_elementwise_floor(half), -3);
    CHECK(__builtin_elementwise_ceil(half), -2);
    CHECK(__builtin_elementwise_trunc(half), -2);
    CHECK(__builtin_elementwise_min(nine, half), -2.5L);
    CHECK(__builtin_elementwise_max(nine, half), 9);
    CHECK(__builtin_elementwise_copysign(nine, half), -9);
    CHECK(__builtin_elementwise_fmod(nine, half), 1.5L);
    /* (all 64 bits of the significand) */
    CHECK(__builtin_elementwise_fma(nine, nine, tiny * 0x1p6L),
          81 + 0x1p-57L);
    CHECK(__builtin_elementwise_abs(-(1 + tiny)), 1 + tiny);
    return failed;
}

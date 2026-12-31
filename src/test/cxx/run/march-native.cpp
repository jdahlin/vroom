/* cxx-run-requires: cpu=x86_64, os!=windows */
/* cxx-run-flags: -march=native -mtune=native */
// -march=native is this machine: no macro names what the processor lacks, and
// the loops the option widens run here.
static int claims_too_much()
{
#ifdef __AVX__
    if (!__builtin_cpu_supports("avx"))
        return 1;
#endif
#ifdef __AVX2__
    if (!__builtin_cpu_supports("avx2"))
        return 1;
#endif
#ifdef __AVX512F__
    if (!__builtin_cpu_supports("avx512f"))
        return 1;
#endif
#ifndef __AVX2__
    if (__builtin_cpu_supports("avx2"))
        return 1;
#endif
    return 0;
}

__attribute__((noinline)) static long sum(const int *values, int count)
{
    long total = 0;
    for (int i = 0; i < count; i++)
        total += values[i];
    return total;
}

int main()
{
    int values[1000];
    for (int i = 0; i < 1000; i++)
        values[i] = i;
    return claims_too_much() || sum(values, 1000) != 499500;
}

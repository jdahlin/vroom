/* x86: __builtin_ia32_clflush in C (CRoaring's benchmarks) */
int main(void)
{
#if defined(__x86_64__)
    static const int value = 7;
    static int line[16];
    line[3] = value;
    __builtin_ia32_clflush(&value);
    __builtin_ia32_clflush(line);
    return value + line[3] - 14;
#else
    return 0;
#endif
}

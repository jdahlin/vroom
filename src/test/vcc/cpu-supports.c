/* x86-64: __builtin_cpu_supports, __builtin_cpu_is and __builtin_cpu_init
   read the C runtime's tables, as CPUID says */
int printf(const char *, ...);

#if defined(__x86_64__) && !defined(_WIN32)
static void cpuid(unsigned leaf, unsigned r[4])
{
    r[2] = 0;
    __asm__("cpuid" : "=a"(r[0]), "=b"(r[1]), "+c"(r[2]), "=d"(r[3])
            : "0"(leaf));
}
#endif

int main(void)
{
    int bad = 0;
#if defined(__x86_64__) && !defined(_WIN32)
    unsigned one[4], seven[4], name[4];
    __builtin_cpu_init();
    cpuid(1, one);
    cpuid(7, seven);
    cpuid(0, name);
    bad += !__builtin_cpu_supports("sse2");
    bad += __builtin_cpu_supports("popcnt") != (int)(one[2] >> 23 & 1);
    bad += __builtin_cpu_supports("bmi2") != (int)(seven[1] >> 8 & 1);
    bad += __builtin_cpu_supports("gfni") != (int)(seven[2] >> 8 & 1);
    /* "Genu"ineIntel */
    bad += __builtin_cpu_is("intel") != (name[1] == 0x756e6547u);
#endif
    printf("%d wrong\n", bad);
    return bad != 0;
}

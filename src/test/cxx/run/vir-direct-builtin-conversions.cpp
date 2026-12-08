/* cxx-run-vflags: -fvir-cxx=only */
// [ext:clang_builtin_functions] a builtin of a fixed type converts its
// arguments to that type.
extern "C" int printf(const char *, ...);

__attribute__((noinline)) void f(int x, short s, long long w)
{
    printf("%d %d %d\n", __builtin_clzll(x), __builtin_ctzll(x),
           __builtin_popcountll(x));
    printf("%llx %x\n", (unsigned long long)__builtin_bswap64(x),
           __builtin_bswap32(s));
    printf("%llx %x %x\n", (unsigned long long)__builtin_bitreverse64(s),
           __builtin_bitreverse8(x), __builtin_bswap16(w));
    printf("%x %llx\n", __builtin_rotateleft8(x, 3),
           (unsigned long long)__builtin_rotateleft64(s, 3));
    printf("%d %d %d\n", __builtin_clrsbll(x), __builtin_clz(w),
           __builtin_parityll(x));
    unsigned c;
    unsigned sum = __builtin_addc(x, s, 0, &c);
    printf("%u %u\n", sum, c);
}

int main()
{
    volatile int x = -3;
    volatile short s = -2;
    volatile long long w = 0x123456789;
    f(x, s, w);
}

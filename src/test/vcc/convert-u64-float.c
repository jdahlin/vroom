/* unsigned 64-bit integers converted to float and double: the top bit set, a
 * low bit that rounds, and the small ones */
int printf(const char *, ...);
__attribute__((noinline)) float to_f(unsigned long long x) { return (float)x; }
__attribute__((noinline)) double to_d(unsigned long long x) { return (double)x; }
int main(void)
{
    unsigned long long v[] = {0, 1, 2, 3, 0x7fffffffffffffffull, 0x8000000000000000ull,
                              0x8000000000000001ull, 0x8000008000000001ull,
                              0xffffffffffffffffull, 0xfffffffffffffc00ull,
                              0x123456789abcdef1ull, 0xc000000000000001ull,
                              16777217ull, 9007199254740993ull};
    for (unsigned i = 0; i < sizeof v / sizeof *v; i++)
        printf("%llu %.9g %.17g\n", v[i], (double)to_f(v[i]), to_d(v[i]));
    return 0;
}

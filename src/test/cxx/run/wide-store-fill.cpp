// Fills by a 32-byte pattern: one vector stored twice a round is one 32-byte store with AVX
// (vir/pass/wide-stores.cpp).  Every byte is checked, those around the fill too, with a call and
// other vectors between two fills.
struct alignas(32) Pattern {
    unsigned short lane[16];
};

#ifdef __x86_64__
#define AVX __attribute__((target("avx")))
#else
#define AVX
#endif

__attribute__((noinline)) int count_of(int n) { return n * 16; }

AVX __attribute__((noinline)) void fill(unsigned short *p, unsigned short x, int count)
{
    const Pattern w = {{x, x, x, x, x, x, x, x, x, x, x, x, x, x, x, x}};
    while (count >= 16) {
        __builtin_memcpy(p, &w, sizeof w);
        p += 16;
        count -= 16;
    }
    while (count-- > 0)
        *p++ = x;
}

AVX __attribute__((noinline)) void fill_rows(unsigned short *p, unsigned short x, int rows)
{
    const Pattern w = {{x, x, x, x, x, x, x, x, x, x, x, x, x, x, x, x}};
    for (int i = 0; i < rows; i++)
        __builtin_memcpy(p + count_of(i), &w, sizeof w);
}

int main()
{
    static unsigned short a[260];
#ifdef __x86_64__
    if (!__builtin_cpu_supports("avx"))
        return 0;
#endif
    for (int n = 0; n < 200; n++) {
        for (unsigned short &x : a)
            x = 7;
        fill(a + 3, static_cast<unsigned short>(0x1234 + n), n);
        for (int i = 0; i < 260; i++) {
            unsigned short want = 7;
            if (i >= 3 && i < 3 + n)
                want = static_cast<unsigned short>(0x1234 + n);
            if (a[i] != want)
                return 1;
        }
    }
    fill_rows(a + 1, 0xbeef, 5);
    for (int i = 0; i < 80; i++)
        if (a[1 + i] != 0xbeef)
            return 2;
    if (a[0] != 7 || a[81] != 7)
        return 3;
    return 0;
}

/* cxx-run-vflags: -fvir-cxx=only */
// the direct VIR builder: an unsigned 64-bit value becomes a float rounded
// once (x86-64 has no instruction for it, [conv.fpint]/2)
#include <stdio.h>

// the bit patterns: the C libraries print %a differently
static unsigned long long bits(double d)
{
    unsigned long long b;
    __builtin_memcpy(&b, &d, sizeof b);
    return b;
}

__attribute__((noinline)) float narrow(unsigned long long v)
{
    return static_cast<float>(v);
}

__attribute__((noinline)) double wide(unsigned long long v)
{
    return static_cast<double>(v);
}

int main()
{
    const unsigned long long values[] = {0,
                                         1,
                                         0x7fffffffffffffffull,
                                         0x8000000000000000ull,
                                         0x8000008000000001ull,
                                         0x8000010000000000ull,
                                         0xfffffe7fffffffffull,
                                         0xffffffffffffffffull};
    for (unsigned long long v : values)
        printf("%llx %llx\n", bits(static_cast<double>(narrow(v))), bits(wide(v)));
    return 0;
}

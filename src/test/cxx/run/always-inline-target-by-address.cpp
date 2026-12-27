// [ext:gnu_attributes] an always_inline function of more target features than its caller has is
// called when it is named through its address, as clang does it; its body, which uses them, would
// not compile in the caller.
extern "C" int printf(const char *, ...);
#if defined(__x86_64__)
#define MORE __attribute__((always_inline, target("sse4.2")))
MORE inline unsigned mixed(unsigned x) { return __builtin_ia32_crc32qi(x, 5); }
#else
#define MORE __attribute__((always_inline))
MORE inline unsigned mixed(unsigned x)
{
    x ^= 5;
    for (int i = 0; i < 8; i++)
        x = x >> 1 ^ (0x82f63b78u & -(x & 1));
    return x;
}
#endif
template <unsigned (*F)(unsigned)> __attribute__((noinline)) unsigned call(unsigned x) { return F(x); }

int main()
{
    printf("%x %x %x\n", call<mixed>(3), (&mixed)(4), (*&mixed)(5));
}

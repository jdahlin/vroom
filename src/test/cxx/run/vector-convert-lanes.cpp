/* __builtin_convertvector between lanes of 1, 2 and 4 bytes, 4 to 32 of them, against the
 * conversion of each lane by itself: x86-64's by unpacking and packing halves
 * (arch/x64/codegen/lane-operations.cpp, convert_by_halves). */
typedef signed char s8;
typedef unsigned char u8;
typedef short s16;
typedef unsigned short u16;
typedef int s32;
typedef unsigned u32;
template <class T, int N> struct Lanes {
    using type [[gnu::vector_size(N * sizeof(T))]] = T;
};

static int failures;

/* a number of each kind: small ones, both ends, and bits that a cut leaves out */
template <class T> static T number(unsigned i)
{
    static const unsigned bits[] = {0,          1,          127,        128,        255,
                                    256,        32767,      32768,      65535,      65536,
                                    0x7fffffff, 0x80000000, 0xffffffff, 0x12345678, 0xfedcba98,
                                    0x00ff80ff, 16777217,   0x80000081, 0xffffff7f, 0xffff8000};
    return static_cast<T>(bits[i % 20]);
}
/* a float that fits a To, near its ends and between two of them */
template <class To> static float fitting(unsigned i)
{
    const bool is_signed = static_cast<To>(-1) < static_cast<To>(1);
    float top = is_signed ? 0.5f : 1.0f;
    for (unsigned k = 0; k < 8 * sizeof(To); k++)
        top *= 2;
    switch (i % 8) {
    case 0: return 0.0f;
    case 1: return 0.99f;
    case 2: return sizeof(To) == 4 ? top * 0.9999999f : top - 0.5f;
    case 3: return is_signed ? -top : 1.5f;
    case 4: return top / 2;
    case 5: return is_signed ? -1.5f : top * 0.75f;
    case 6: return is_signed ? -0.5f : 2.0f;
    default: return 100.25f;
    }
}
template <class To, class From> [[gnu::noinline]] static void apply(To *out, const From *in)
{
    *out = __builtin_convertvector(*in, To);
}
template <class To, class From, int N> static void check(const From *lanes)
{
    typename Lanes<From, N>::type in;
    typename Lanes<To, N>::type out;
    for (int i = 0; i < N; i++)
        in[i] = lanes[i];
    apply(&out, &in);
    for (int i = 0; i < N; i++) {
        volatile From one = lanes[i];
        const To want = static_cast<To>(one);
        failures += out[i] != want;
    }
}
template <class To, class From> static void widths(const From *lanes)
{
    check<To, From, 2>(lanes);
    check<To, From, 4>(lanes);
    check<To, From, 8>(lanes);
    check<To, From, 16>(lanes);
    check<To, From, 32>(lanes);
}
template <class To, class From> static void integers()
{
    From lanes[32];
    for (unsigned at = 0; at < 20; at += 3) {
        for (unsigned i = 0; i < 32; i++)
            lanes[i] = number<From>(at + i);
        widths<To, From>(lanes);
    }
}
template <class To> static void floats()
{
    float lanes[32];
    for (unsigned at = 0; at < 8; at++) {
        for (unsigned i = 0; i < 32; i++)
            lanes[i] = fitting<To>(at + i);
        widths<To, float>(lanes);
    }
}
template <class From> static void from()
{
    integers<s8, From>();
    integers<u8, From>();
    integers<s16, From>();
    integers<u16, From>();
    integers<s32, From>();
    integers<u32, From>();
    integers<float, From>();
}

int main()
{
    from<s8>();
    from<u8>();
    from<s16>();
    from<u16>();
    from<s32>();
    from<u32>();
    floats<s8>();
    floats<u8>();
    floats<s16>();
    floats<u16>();
    floats<s32>();
    floats<u32>();
    return failures != 0;
}

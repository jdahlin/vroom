/* cxx-run-requires: os!=windows */
/* [ext:gnu_attributes] packed, aligned and #pragma pack of bit-fields: at
   the next bit, in more bytes than its type has; the others' are
   left alone, also past the object. */
extern "C" int printf(const char *, ...);

struct [[gnu::packed]] Whole {
    unsigned char a : 7;
    unsigned long long wide : 50;
    signed int b : 5;
    bool c : 1;
    long long d : 33;
};
#pragma pack(push, 2)
struct Limited {
    signed char a : 3;
    int b : 30;
    short c : 9;
    long long d : 50;
};
#pragma pack(pop)
struct [[gnu::packed]] Made {
    unsigned a : 3;
    unsigned b : 32;
};
static_assert(sizeof(Whole) == 12 && alignof(Whole) == 1);
static_assert(sizeof(Limited) == 12 && alignof(Limited) == 2);
static_assert(sizeof(Made) == 5);

constexpr Whole constant{100, 0x2cba9876543210u, -9, true, -4000000000};
constexpr long long folded()
{
    Whole w{1, 2, 3, false, 4};
    w.wide = (1ull << 50) - 6;
    w.b = -16;
    w.d -= 10;
    ++w.a;
    return static_cast<long long>(w.wide) * 1000 + w.b * 100 + w.d * 10 + w.a +
           w.c;
}
static_assert(folded() == 1125899906842616342);

struct Guarded {
    unsigned char before;
    Whole w;
    unsigned char after;
};

[[gnu::noinline]] void change(Whole &w, unsigned long long by)
{
    w.a += 3;
    w.wide ^= by;
    w.b--;
    w.c = !w.c;
    w.d = w.d * 2 + 1;
}
[[gnu::noinline]] Made passed(Made m, unsigned b)
{
    m.b += b;
    m.a = 5;
    return m;
}

template <class T> void bytes(const char *name, const T &object)
{
    printf("%s", name);
    for (unsigned i = 0; i < sizeof(T); i++)
        printf(" %02x", reinterpret_cast<const unsigned char *>(&object)[i]);
    printf("\n");
}

int main()
{
    static Guarded g;
    g.before = g.after = 0xa5;
    g.w = constant;
    bytes("constant", g);
    change(g.w, 0x1111111111111u);
    bytes("changed", g);
    printf("%d %llx %d %d %lld\n", g.w.a, g.w.wide, g.w.b, g.w.c, g.w.d);
    static Limited l;
    l.a = -3;
    l.b = 0x12345678;
    l.c = -200;
    l.d = -0x123456789abcd;
    bytes("limited", l);
    printf("%d %x %d %llx\n", l.a, l.b, l.c, static_cast<long long>(l.d));
    Made made = passed({1, 0xfffffff0u}, 0x20);
    printf("passed %d %x\n", made.a, made.b);
    return !(folded() == 1125899906842616342 && g.before == 0xa5 &&
             g.after == 0xa5 && l.c == -200);
}

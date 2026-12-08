// [class.bit] bit-fields whose bytes are 3, 5, 6 or 7: loads, stores,
// increments and lists that leave the neighbouring bytes alone
/* cxx-run-vflags: -fvir-cxx=only */
extern "C" int printf(const char *, ...);

struct [[gnu::packed]] three {
    int a : 20;
    unsigned char after;
};
struct [[gnu::packed]] five {
    unsigned low : 4;
    long long b : 33;
    unsigned char after;
};
struct [[gnu::packed]] six {
    unsigned long long c : 45;
    unsigned char after;
};
struct [[gnu::packed]] seven {
    unsigned low : 3;
    long long d : 50;
    unsigned char after;
};

__attribute__((noinline)) void change(three &t, five &f, six &s, seven &v,
                                      long long n)
{
    t.a = static_cast<int>(n);
    f.b = n;
    s.c = static_cast<unsigned long long>(n);
    v.d = n;
    ++t.a;
    f.b += 3;
    s.c--;
    v.d ^= 5;
}

__attribute__((noinline)) void show(const three &t, const five &f,
                                    const six &s, const seven &v)
{
    printf("%d %d %u %lld %d %llu %d %u %lld %d\n", t.a, t.after,
           unsigned(f.low), static_cast<long long>(f.b), f.after,
           static_cast<unsigned long long>(s.c), s.after, unsigned(v.low),
           static_cast<long long>(v.d), v.after);
}

int main()
{
    volatile long long values[] = {0, 1, -1, 0x123456789abcdell, -524288};
    for (long long n : values) {
        three t{7, 201};
        five f{9, 11, 202};
        six s{13, 203};
        seven v{5, 17, 204};
        show(t, f, s, v);
        change(t, f, s, v, n);
        show(t, f, s, v);
    }
}

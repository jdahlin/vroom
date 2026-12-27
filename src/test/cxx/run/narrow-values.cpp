// What a narrow parameter, a narrow result and a narrow store hold above their bytes: nothing the
// other side may read.  Calls go through pointers the compiler cannot see through, so that caller
// and callee are compiled apart; each is checked against the same arithmetic on long long.
extern "C" int printf(const char *, ...);

typedef unsigned char u8;
typedef signed char s8;
typedef unsigned short u16;

template <class T>
struct Operations {
    __attribute__((noinline)) static T sum(T a, T b) { return a + b; }
    __attribute__((noinline)) static T difference(T a, T b) { return a - b; }
    __attribute__((noinline)) static T product(T a, T b) { return a * b; }
    __attribute__((noinline)) static T mixed(T a, T b)
    {
        return (~a ^ b) + (a >> 3) - (b << 2);
    }
    __attribute__((noinline)) static T quotient(T a, T b)
    {
        T s = a + b;
        return s / 7;
    }
    __attribute__((noinline)) static T larger(T a, T b)
    {
        T s = a + b;
        if (s > a)
            return s;
        return b - a;
    }
    __attribute__((noinline)) static T looped(T a, T b)
    {
        T s = 0;
        for (int i = 0; i < 5; i++)
            s = s * 3 + (a ^ (b + i));
        return s;
    }
};

template <class T>
long long expected(int which, long long a, long long b)
{
    switch (which) {
    case 0:
        return static_cast<T>(a + b);
    case 1:
        return static_cast<T>(a - b);
    case 2:
        return static_cast<T>(a * b);
    case 3:
        return static_cast<T>((~a ^ b) + (a >> 3) - (b * 4));
    case 4:
        return static_cast<T>(a + b) / 7;
    case 5:
        if (static_cast<T>(a + b) > a)
            return static_cast<T>(a + b);
        return static_cast<T>(b - a);
    default: {
        long long s = 0;
        for (int i = 0; i < 5; i++)
            s = static_cast<T>(s * 3 + (a ^ (b + i)));
        return s;
    }
    }
}

static long checked, wrong;

template <class T>
void check(const char *name)
{
    typedef Operations<T> O;
    T (*volatile operation[])(T, T) = {O::sum,      O::difference, O::product,
                                       O::mixed,    O::quotient,   O::larger,
                                       O::looped};
    static const int values[] = {0,   1,     2,     7,      100,   127,  128,
                                 200, 255,   256,   257,    32767, 32768, 65535,
                                 -1,  -2,    -128,  -129,   -300,  -32768, 65792};
    long before = wrong;
    for (int which = 0; which < 7; which++)
        for (int x : values)
            for (int y : values) {
                T a = static_cast<T>(x), b = static_cast<T>(y);
                // the arguments and the result converted here, from and to int
                int have = operation[which](static_cast<T>(x), static_cast<T>(y));
                checked++;
                if (have != expected<T>(which, a, b))
                    wrong++;
            }
    printf("%s: %ld wrong\n", name, wrong - before);
}

__attribute__((noinline)) bool both(bool a, bool b)
{
    return a & b;
}
__attribute__((noinline)) bool odd(int x)
{
    return x & 1;
}
bool (*volatile both_of)(bool, bool) = both;
bool (*volatile odd_of)(int) = odd;

struct Packed {
    u8 a, b;
    s8 c;
    u16 d;
};
__attribute__((noinline)) void store(Packed *p, int x, int y)
{
    p->a = x + y;
    p->b = (x & 255) * (y & 255);
    p->c = -x;
    p->d = static_cast<u8>(x) << 4;
}

int main()
{
    check<u8>("unsigned char");
    check<s8>("signed char");
    check<u16>("unsigned short");
    check<short>("short");
    int yes = 0;
    for (int i = 0; i < 1024; i++) {
        yes += both_of(odd_of(i), odd_of(i >> 8));
        if (odd_of(i) == true)
            yes += 1000;
    }
    printf("%d\n", yes);
    Packed p[2] = {};
    store(&p[0], 300, 77);
    store(&p[1], -5, 1000);
    for (const Packed &q : p)
        printf("%d %d %d %d\n", q.a, q.b, q.c, q.d);
    printf("%ld checked, %ld wrong\n", checked, wrong);
    return wrong != 0;
}

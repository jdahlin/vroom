/* Every operator on an _Atomic object of every kind of type, and of a right operand of another: the value of the
   expression, and what the object then holds, are those of the same type without _Atomic (C11 6.5.16.2p3), and the
   right operand is evaluated once. */
#include <stdio.h>

static int calls;
static int once(int v)
{
    calls++;
    return v;
}

static int failures;
#define SAME(T, op, x, y)                                                      \
    if (!((x) == (y))) {                                                       \
        failures++;                                                            \
        printf("%s %s\n", #T, op);                                             \
    }

#define ASSIGNED(T, op, start, right)                                          \
    {                                                                          \
        _Atomic T x = (T)(start);                                              \
        T y = (T)(start);                                                      \
        SAME(T, #op " " #right, x op(once(1) ? (right) : (right)),             \
             y op(right))                                                      \
        SAME(T, #op " " #right, x, y)                                          \
    }
#define SUMS(T, start, right)                                                  \
    ASSIGNED(T, =, start, right)                                               \
    ASSIGNED(T, +=, start, right)                                              \
    ASSIGNED(T, -=, start, right)                                              \
    ASSIGNED(T, *=, start, right)                                              \
    ASSIGNED(T, /=, start, right)
#define BITS(T, start, right)                                                  \
    ASSIGNED(T, %=, start, right)                                              \
    ASSIGNED(T, &=, start, right)                                              \
    ASSIGNED(T, |=, start, right)                                              \
    ASSIGNED(T, ^=, start, right)                                              \
    ASSIGNED(T, <<=, start, right)                                             \
    ASSIGNED(T, >>=, start, right)
#define STEPS(T, start)                                                        \
    {                                                                          \
        _Atomic T x = (T)(start);                                              \
        T y = (T)(start);                                                      \
        SAME(T, "x++", x++, y++)                                               \
        SAME(T, "x++", x, y)                                                   \
        SAME(T, "++x", ++x, ++y)                                               \
        SAME(T, "++x", x, y)                                                   \
        SAME(T, "x--", x--, y--)                                               \
        SAME(T, "x--", x, y)                                                   \
        SAME(T, "--x", --x, --y)                                               \
        SAME(T, "--x", x, y)                                                   \
    }
#define OF(name, T, start)                                                     \
    static void name(void)                                                     \
    {                                                                          \
        STEPS(T, start)                                                        \
        SUMS(T, start, 3)                                                      \
        SUMS(T, start, 1.5f)                                                   \
        SUMS(T, start, 2.25)                                                   \
        SUMS(T, start, 2.25L)                                                  \
        SUMS(T, start, (_Bool)1)                                               \
        SUMS(T, start, (unsigned char)200)                                     \
        SUMS(T, start, 5000000000LL)                                           \
        SUMS(T, start, (__int128)7)                                            \
        SUMS(T, start, (_BitInt(20))9)                                         \
    }
#define INTEGER(name, T, start)                                                \
    OF(name##_sums, T, start)                                                  \
    static void name(void)                                                     \
    {                                                                          \
        name##_sums();                                                         \
        STEPS(T, -1)                                                           \
        STEPS(T, ~0ull >> 1)                                                   \
        BITS(T, start, 3)                                                      \
        BITS(T, start, 5LL)                                                    \
        BITS(T, start, (_Bool)1)                                               \
        BITS(T, start, (__int128)6)                                            \
        BITS(T, start, (_BitInt(20))2)                                         \
    }

INTEGER(of_bool, _Bool, 1)
INTEGER(of_char, signed char, 12)
INTEGER(of_uchar, unsigned char, 20)
INTEGER(of_short, short, -327)
INTEGER(of_ushort, unsigned short, 655)
INTEGER(of_int, int, -77)
INTEGER(of_uint, unsigned, 1000)
INTEGER(of_long, long long, -123456)
INTEGER(of_ulong, unsigned long long, 99)
OF(of_float, float, 2.5f)
OF(of_double, double, -3.75)

struct three {
    char a, b, c;
};
struct eight {
    short a;
    int b;
};
typedef int pair __attribute__((vector_size(8)));

static struct three made(int a)
{
    struct three t = {(char)a, (char)(a + 1), (char)(a + 2)};
    return t;
}

static _Atomic struct three shared;
static struct {
    char before;
    _Atomic struct eight inside;
    _Atomic(int *) at;
} held;

static int is_three(struct three t, int a)
{
    return t.a == a && t.b == a + 1 && t.c == a + 2;
}

static int objects(void)
{
    _Atomic struct three local = made(5);
    struct three t = local;
    if (!is_three(t, 5))
        return 1;
    t = shared = made(40);
    if (!is_three(t, 40))
        return 2;
    t = shared;
    if (!is_three(t, 40))
        return 3;
    held.inside = (struct eight){.a = 7, .b = 8};
    struct eight e = held.inside;
    if (e.a != 7 || e.b != 8)
        return 4;
    _Atomic pair v = (pair){1, 2};
    pair w = v;
    if (w[0] != 1 || w[1] != 2)
        return 5;
    v = (pair){3, 4};
    w = v;
    if (w[0] != 3 || w[1] != 4)
        return 6;
    /* (the bytes of the padding are zero, as an exchange compares them) */
    _Atomic struct three same = made(40);
    if (__builtin_memcmp((void *)&same, (void *)&shared, sizeof same))
        return 7;
    return 0;
}

static int values[9];
static int pointers(void)
{
    held.at = values;
    if (held.at++ != values || ++held.at != values + 2)
        return 1;
    if ((held.at += 5) != values + 7 || (held.at -= (char)3) != values + 4)
        return 2;
    if (held.at-- != values + 4 || --held.at != values + 2)
        return 3;
    _Atomic(int(*)[3]) row = (int(*)[3])values;
    row += 2;
    return *row != values + 6;
}

static int by_value(_Atomic int a, _Atomic double b, _Atomic(char *) c)
{
    a += 2;
    b *= 2;
    c++;
    return a + (int)b + *c;
}

int main(void)
{
    of_bool();
    of_char();
    of_uchar();
    of_short();
    of_ushort();
    of_int();
    of_uint();
    of_long();
    of_ulong();
    of_float();
    of_double();
    char text[] = {0, 9};
    if (failures || calls != 765)
        return printf("%d, calls %d\n", failures, calls);
    if (objects())
        return 10 + objects();
    if (pointers())
        return 20 + pointers();
    return by_value(1, 2.5, text) != 17;
}

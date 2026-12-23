/* cxx-run-flags: -std=c++20 -fsema2 */
/* [ext:clang_bit_int] [abi:calls]: _BitInt as parameters, results, members
   of classes passed and returned, variable arguments, bit-fields and
   static objects */
typedef _BitInt(7) s7;
typedef unsigned _BitInt(13) u13;
typedef _BitInt(37) s37;
typedef _BitInt(65) s65;
typedef unsigned _BitInt(100) u100;
typedef _BitInt(128) s128;

volatile int seed = 123456;

struct Mixed {
    s65 a;
    u13 b;
    u100 c;
};
struct Fields {
    _BitInt(9) f : 5;
    unsigned _BitInt(40) y : 33;
    u100 z;
    _BitInt(3) g[3];
};

s65 spilled(long long a, long long b, long long c, long long d, long long e,
            s65 f, long long g, u100 h)
{
    return f + static_cast<s65>(h) + a + b + c + d + e + g;
}
Mixed through(Mixed m, s37 narrow, u13 other)
{
    return Mixed{m.a + narrow, static_cast<u13>(m.b + other), m.c * 3};
}
s128 wide(int a, s128 b, int c, s128 d, s128 e)
{
    return b + d + e + a + c;
}
u100 summed(int count, ...)
{
    __builtin_va_list list;
    __builtin_va_start(list, count);
    u100 total = 0;
    for (int i = 0; i < count; i++) {
        total += __builtin_va_arg(list, u100);
        total += __builtin_va_arg(list, u13);
        total += __builtin_va_arg(list, s65);
    }
    __builtin_va_end(list);
    return total;
}
struct Base {
    virtual s65 times(s7 a)
    {
        return a * static_cast<s65>(1000);
    }
};

s65 negative = -5;
u100 ones = static_cast<u100>(-1);
s7 small = 63;

int main()
{
    int n = 0, s = seed;
    n += spilled(1, 2, 3, 4, 5, s, 6, 7) != s + 28;
    Mixed m = through(Mixed{s, static_cast<u13>(s), static_cast<u100>(s)}, -1,
                      8000);
    n += m.a != s - 1;
    n += m.b != static_cast<u13>((s % 8192) + 8000);
    n += m.c != static_cast<u100>(s * 3);
    n += wide(1, s, 2, static_cast<s128>(s) * s * s, -s) !=
         static_cast<s128>(123456) * 123456 * 123456 + 3;
    n += summed(2, static_cast<u100>(s), static_cast<u13>(5),
                static_cast<s65>(-5), static_cast<u100>(1),
                static_cast<u13>(2), static_cast<s65>(-3)) !=
         static_cast<u100>(s);
    Fields f{};
    f.f = s + 7;
    f.y = -s;
    f.z = static_cast<u100>(-s);
    f.g[2] = 3;
    n += f.f != static_cast<_BitInt(5)>(s + 7);
    n += f.y != static_cast<unsigned long long>(-static_cast<long long>(s)) %
                    (1ULL << 33);
    n += f.z + static_cast<u100>(s) != 0;
    n += f.g[2] != 3;
    f.f += 9;
    f.y++;
    n += f.f != static_cast<_BitInt(5)>(s + 16);
    n += negative != -5 || ones + static_cast<u100>(1) != 0 || small != 63;
    Base base;
    Base *p = &base;
    n += p->times(static_cast<s7>(s)) != static_cast<s7>(s) * 1000;
    auto closure = [m](u13 x) { return x + m.a; };
    n += closure(static_cast<u13>(1)) != s;
    return n;
}

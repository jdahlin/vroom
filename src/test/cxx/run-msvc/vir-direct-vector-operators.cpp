/* cxx-run-vflags: -fvir-cxx=only */
/* [ext:gnu_vector_size] the direct VIR builder's vector operators, scalar
   operands, compound assignments and clang's shuffle, elementwise and
   reduction builtins */
extern "C" int printf(const char *, ...);
typedef int v4si __attribute__((vector_size(16)));
typedef unsigned v4su __attribute__((vector_size(16)));
typedef float v4sf __attribute__((vector_size(16)));
typedef double v2df __attribute__((vector_size(16)));
typedef signed char v16qi __attribute__((vector_size(16)));
typedef unsigned char v8qu __attribute__((vector_size(8)));
typedef signed char v8qi __attribute__((vector_size(8)));
typedef short v16hi __attribute__((vector_size(32)));

#define SHOW(e)                                                                \
    do {                                                                       \
        auto v = (e);                                                          \
        for (unsigned i = 0; i < sizeof v / sizeof v[0]; i++)                  \
            printf("%g ", (double)v[i]);                                       \
        printf("\n");                                                          \
    } while (0)

__attribute__((noinline)) static void integers(v4si a, v4si b, int s)
{
    SHOW(a + b);
    SHOW(a - s);
    SHOW(s * a);
    SHOW(b / a);
    SHOW(b % a);
    SHOW(a << 2);
    SHOW(a == b);
    SHOW(a < s);
    SHOW(a >= b);
    SHOW(a && b);
    SHOW(a || b);
    SHOW(-a);
    SHOW(~a);
    SHOW(!a);
    v4si k = a;
    k += b;
    k *= 3;
    k -= s;
    k <<= 1;
    k >>= 1;
    k ^= b;
    k %= 7;
    SHOW(k);
}

__attribute__((noinline)) static void others(v4su u, v4sf f, v2df d, v16qi c,
                                             v8qu q, v16hi h)
{
    SHOW(u / 3u);
    SHOW(u > 2u);
    SHOW(u + -1);
    SHOW(f < 2.0f);
    SHOW(f != f);
    SHOW(-f);
    SHOW(f * 0.5);
    f /= 4;
    SHOW(f);
    SHOW(d == 1.5);
    SHOW(d / 3);
    SHOW(c * c);
    SHOW(c >> 1);
    SHOW(c / 3);
    SHOW(q - 7);
    SHOW((v8qi)(q > 100));
    SHOW(h + h * 3);
    SHOW(h < 0);
}

template <class T> __attribute__((noinline)) static void scalars(T x, T y)
{
    printf("%lld %lld %lld %lld\n",
           (long long)__builtin_elementwise_add_sat(x, y),
           (long long)__builtin_elementwise_sub_sat(x, y),
           (long long)__builtin_elementwise_min(x, y),
           (long long)__builtin_elementwise_max(x, y));
}

template <class T> static void range(T low, T high)
{
    T values[6] = {low, high, T(0), T(1), T(-1), T(100)};
    for (int i = 0; i < 6; i++)
        for (int j = 0; j < 6; j++)
            scalars<T>(values[i], values[j]);
}

__attribute__((noinline)) static void builtins(v4si a, v4si b, v16qi c,
                                               v4su u)
{
    SHOW(__builtin_shufflevector(a, b, 7, 0, 5, 2));
    SHOW(__builtin_elementwise_min(a, b));
    SHOW(__builtin_elementwise_max(a, b));
    SHOW(__builtin_elementwise_add_sat(c, c));
    SHOW(__builtin_elementwise_sub_sat(c, -c));
    SHOW(__builtin_elementwise_add_sat(u, u));
    SHOW(__builtin_elementwise_abs(a));
    SHOW(__builtin_elementwise_abs(c));
    printf("%d %d %d %d %d %d\n", __builtin_reduce_add(a),
           __builtin_reduce_max(a), __builtin_reduce_min(a),
           __builtin_reduce_and(a), __builtin_reduce_or(a),
           __builtin_reduce_xor(a));
    printf("%d %g %g\n", __builtin_elementwise_abs(a[1]),
           (double)__builtin_elementwise_abs(-1.5f),
           __builtin_elementwise_abs(-2.5));
}

int main()
{
    v4si a = {1, -2, 3, 4}, b = {10, 20, -30, 3};
    v4su u = {1, 2, 3, 4000000000u};
    v4sf f = {1.5f, 2, 3, 4};
    v2df d = {1.5, -9};
    v16qi c = {-128, 127, 1, -1, 100, -100, 5, 0, 9, 8, 7, 6, 5, 4, 3, 2};
    v8qu q = {0, 1, 6, 7, 8, 101, 200, 255};
    v16hi h = {1, -1, 2, -2, 3, -3, 4, -4, 5, -5, 6, -6, 7, -7, 8, -8};
    integers(a, b, 5);
    others(u, f, d, c, q, h);
    builtins(a, b, c, u);
    range<signed char>(-128, 127);
    range<unsigned short>(0, 65535);
    range<int>(-2147483647 - 1, 2147483647);
    range<unsigned>(0, 4294967295u);
    range<long>(-9223372036854775807L - 1, 9223372036854775807L);
    range<unsigned long>(0, ~0UL);
}

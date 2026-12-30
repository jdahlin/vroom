// [impl.clang] vectors of at most 4 bytes as arguments, on the stack too, and as results; any vector to an ellipsis
#include <string.h>

template <class T, int N> using Vector = T __attribute__((ext_vector_type(N)));

template <class V>
__attribute__((noinline)) V second(int a, int b, int c, int d, int e, V v, int f, int g, V w, int h, V x)
{
    asm volatile("" : : "r"(a + b + c + d + e + f + g + h));
    return memcmp(&v, &x, sizeof v) ? v : w;
}

template <class V> __attribute__((noinline)) V variadic(int count, ...)
{
    __builtin_va_list list;
    __builtin_va_start(list, count);
    V last{};
    while (count--)
        last = __builtin_va_arg(list, V);
    __builtin_va_end(list);
    return last;
}

template <class T, int N> int check()
{
    using V = Vector<T, N>;
    V one{}, two{};
    for (int i = 0; i < N; i++) {
        one[i] = T(i + 1);
        two[i] = T(-3 - 7 * i);
    }
    V (*volatile call)(int, int, int, int, int, V, int, int, V, int, V) = second<V>;
    V got = call(1, 2, 3, 4, 5, one, 6, 7, two, 8, one);
    V other = call(1, 2, 3, 4, 5, two, 6, 7, one, 8, one);
    V last = variadic<V>(2, one, two);
    for (int i = 0; i < N; i++)
        if (got[i] != two[i] || other[i] != two[i] || last[i] != two[i])
            return 1;
    return 0;
}

int main()
{
    using Four = Vector<float, 4>;
    using Two = Vector<int, 2>;
    Four four = variadic<Four>(3, Four{}, Four{}, Four{1, 2, 3, 4});
    Two two = variadic<Two>(2, Two{}, Two{5, 6});
    if (four[0] != 1 || four[3] != 4 || two[0] != 5 || two[1] != 6)
        return 2;
    int failed = check<signed char, 1>() | check<signed char, 2>() << 1 | check<unsigned char, 3>() << 2 |
                 check<unsigned char, 4>() << 3 | check<short, 1>() << 4 | check<unsigned short, 2>() << 5 |
                 check<int, 1>() << 6 | check<float, 1>() << 7;
#if !defined(__wasm__) // (no _Float16)
    failed |= check<_Float16, 1>() << 8 | check<_Float16, 2>() << 9;
#endif
    return failed != 0;
}

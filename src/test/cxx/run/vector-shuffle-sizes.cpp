/* cxx-run-flags: -std=c++20 */
/* [ext:gnu_vector_size] __builtin_shufflevector between vectors of 4 to 64 bytes, of lanes of
   1 to 8 bytes, from one operand or two, in regular and irregular orders: against the lanes picked
   one by one; built with the target's instructions and with pshufb */
extern "C" int printf(const char *, ...);
template <class T, int N> struct Vec {
    using type [[gnu::vector_size(N * sizeof(T))]] = T;
};
static int failures;
template <int Seed, int I, int From> constexpr int picked()
{
    constexpr unsigned mixed = (I * 2654435761u + Seed * 40503u) >> 7;
    if constexpr (Seed == 0)
        return I % From; /* in order */
    else if constexpr (Seed == 1)
        return I / 4 % From; /* each four times */
    else if constexpr (Seed == 2)
        return (I / 4 * 4 + 3) % From; /* the last of four */
    else if constexpr (Seed == 3)
        return From - 1 - I % From; /* backwards */
    else if constexpr (Seed == 4)
        return (I / 2 + I % 2 * (From / 2)) % From; /* interleaved */
    else if constexpr (Seed == 5)
        return (From / 2 + I) % From; /* the upper half */
    else if constexpr (Seed == 6)
        return I % 3 == 2 ? -1 : I % From; /* any lane, here and there */
    else
        return mixed % From;
}
template <int... I> struct Indices {};
template <int N, int... I> struct Count : Count<N - 1, N - 1, I...> {};
template <int... I> struct Count<0, I...> {
    using type = Indices<I...>;
};
#define PICK(NAME, TARGET)                                                       \
    template <class T, int From, int To, int Seed, int... I>                     \
    TARGET __attribute__((noinline)) static void NAME(                           \
        const typename Vec<T, From>::type *a, const typename Vec<T, From>::type *b, \
        typename Vec<T, To>::type *out, Indices<I...>)                           \
    {                                                                            \
        *out = __builtin_shufflevector(*a, *b, picked<Seed, I, 2 * From>()...);  \
    }
PICK(plain, )
#if defined(__x86_64__)
PICK(table, __attribute__((target("ssse3"))))
#else
PICK(table, )
#endif
template <class T, int From, int To, int Seed> static void check()
{
    typename Vec<T, From>::type a, b;
    typename Vec<T, To>::type made[2];
    for (int i = 0; i < From; i++) {
        a[i] = (T)(i + 1);
        b[i] = (T)(From + i + 1);
    }
    typename Count<To>::type all;
    plain<T, From, To, Seed>(&a, &b, &made[0], all);
    table<T, From, To, Seed>(&a, &b, &made[1], all);
    auto each = [&]<int... I>(Indices<I...>) {
        const int from[] = {picked<Seed, I, 2 * From>()...};
        for (int k = 0; k < 2; k++)
            for (int i = 0; i < To; i++)
                if (from[i] >= 0 && made[k][i] != (T)(from[i] + 1)) {
                    printf("%d lanes of %d to %d, order %d, build %d: lane %d\n", From,
                           (int)sizeof(T), To, Seed, k, i);
                    failures++;
                }
    };
    each(all);
}
template <class T, int From, int To> static void orders()
{
    check<T, From, To, 0>();
    check<T, From, To, 1>();
    check<T, From, To, 2>();
    check<T, From, To, 3>();
    check<T, From, To, 4>();
    check<T, From, To, 5>();
    check<T, From, To, 6>();
    check<T, From, To, 7>();
    check<T, From, To, 8>();
}
template <class T, int From> static void results()
{
    orders<T, From, 4 / sizeof(T) ? 4 / sizeof(T) : 1>();
    orders<T, From, 8 / sizeof(T)>();
    orders<T, From, 16 / sizeof(T)>();
    orders<T, From, 32 / sizeof(T)>();
}
template <class T> static void operands()
{
    results<T, 4 / sizeof(T) ? 4 / sizeof(T) : 1>();
    results<T, 8 / sizeof(T)>();
    results<T, 16 / sizeof(T)>();
    results<T, 32 / sizeof(T)>();
}
int main()
{
    operands<unsigned char>();
    operands<short>();
    operands<int>();
    operands<float>();
    operands<long long>();
    printf("%d failures\n", failures);
    return failures != 0;
}

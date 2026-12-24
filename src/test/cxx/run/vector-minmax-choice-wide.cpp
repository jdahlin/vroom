/* cxx-run-requires: cpu=x86_64, os!=windows, feature=avx512bw */
/* cxx-run-flags: -mavx512f -mavx512bw -mavx512vl -mavx512dq */
/* The smaller and larger lanes chosen by a compare (minps and maxps where the compare is strict and
   chooses between the values it compares), with the lanes where the order of the operands shows:
   equal zeros of two signs, and a NaN on either side. */
extern "C" int printf(const char *, ...);
typedef float F16 __attribute__((vector_size(16)));
typedef int I16 __attribute__((vector_size(16)));
typedef double D16 __attribute__((vector_size(16)));
typedef long long L16 __attribute__((vector_size(16)));
typedef float F32 __attribute__((vector_size(32)));
typedef int I32 __attribute__((vector_size(32)));
typedef double D32 __attribute__((vector_size(32)));
typedef long long L32 __attribute__((vector_size(32)));
typedef float F64 __attribute__((vector_size(64)));
typedef int I64 __attribute__((vector_size(64)));
typedef double D64 __attribute__((vector_size(64)));
typedef long long L64 __attribute__((vector_size(64)));
template <class V, class M> static inline V choose(M c, V t, V e)
{
    return (V)(((M)t & c) | ((M)e & ~c));
}
#define CHOICE(NAME, TEST, SET, CLEAR)                                    \
    template <class V, class M> [[gnu::noinline]] V NAME(V a, V b)       \
    {                                                                    \
        return choose<V, M>(TEST, SET, CLEAR);                           \
    }
CHOICE(less_first, a < b, a, b)
CHOICE(less_second, a < b, b, a)
CHOICE(greater_first, a > b, a, b)
CHOICE(greater_second, a > b, b, a)
CHOICE(at_most_first, a <= b, a, b)
CHOICE(at_least_first, a >= b, a, b)
CHOICE(not_less, ~(a < b), a, b)

template <class V, class M> void show(const char *name, V v)
{
    M bits = (M)v;
    printf("%s", name);
    for (unsigned i = 0; i < sizeof v / sizeof v[0]; i++)
        printf(" %llx", (unsigned long long)bits[i]);
    printf("\n");
}
template <class V, class M> void run()
{
    const float nan = __builtin_nanf("");
    const float first[] = {1.0f, 0.0f, -0.0f, nan, 2.0f, -3.0f, __builtin_inff(), 5.0f};
    const float second[] = {2.0f, -0.0f, 0.0f, 1.0f, nan, -4.0f, 7.0f, 5.0f};
    V a{}, b{};
    for (unsigned at = 0; at < 8; at += sizeof a / sizeof a[0]) {
        for (unsigned i = 0; i < sizeof a / sizeof a[0]; i++) {
            a[i] = first[(at + i) % 8];
            b[i] = second[(at + i) % 8];
        }
        show<V, M>("less first", less_first<V, M>(a, b));
        show<V, M>("less second", less_second<V, M>(a, b));
        show<V, M>("greater first", greater_first<V, M>(a, b));
        show<V, M>("greater second", greater_second<V, M>(a, b));
        show<V, M>("at most first", at_most_first<V, M>(a, b));
        show<V, M>("at least first", at_least_first<V, M>(a, b));
        show<V, M>("not less", not_less<V, M>(a, b));
    }
}

int main()
{
    run<F16, I16>();
    run<D16, L16>();
    run<F32, I32>();
    run<D32, L32>();
    run<F64, I64>();
    run<D64, L64>();
}

/* [ext:gnu_vector_size] vectors shifted by one count of every width and sign, known when compiling,
   after inlining or only at run time, and the narrowing that follows: against the lanes shifted one
   by one */
extern "C" int printf(const char *, ...);
template <class T, int N> struct Vec {
    using type [[gnu::vector_size(N * sizeof(T))]] = T;
};
static int failures;
template <class T, int N> struct Shifts {
    using V = typename Vec<T, N>::type;
    static inline V down_by(const V &x, int k) { return x >> k; }
    static inline V up_by(const V &x, int k) { return x << k; }
    __attribute__((noinline)) static V down(V x, int k) { return x >> k; }
    __attribute__((noinline)) static V up(V x, int k) { return x << k; }
    __attribute__((noinline)) static void in_memory(V *x, const int *k) { *x = *x >> *k << *k; }
    __attribute__((noinline)) static V down_three(V x) { return down_by(x, 3); }
    __attribute__((noinline)) static V up_five(V x) { return up_by(x, 5); }
    static void check(const char *what, const V &got, const T *want)
    {
        for (int i = 0; i < N; i++)
            if (got[i] != want[i]) {
                printf("%s: %d lanes of %d bytes, lane %d\n", what, N, (int)sizeof(T), i);
                failures++;
            }
    }
    static void run()
    {
        V x = {};
        T want[N];
        for (int i = 0; i < N; i++)
            x[i] = (T)(0x9e3779b97f4a7c15ull * (i + 1) >> (i % 3));
        for (int k = 0; k < (int)sizeof(T) * 8; k++) {
            for (int i = 0; i < N; i++)
                want[i] = (T)(x[i] >> k);
            check("down", down(x, k), want);
            for (int i = 0; i < N; i++)
                want[i] = (T)((unsigned long long)x[i] << k);
            check("up", up(x, k), want);
            for (int i = 0; i < N; i++)
                want[i] = (T)((unsigned long long)(T)(x[i] >> k) << k);
            V y = x;
            in_memory(&y, &k);
            check("in memory", y, want);
        }
        for (int i = 0; i < N; i++)
            want[i] = (T)(x[i] >> 3);
        check("down three", down_three(x), want);
        for (int i = 0; i < N; i++)
            want[i] = (T)((unsigned long long)x[i] << 5);
        check("up five", up_five(x), want);
    }
};
using S8 = Vec<unsigned short, 8>::type;
using W8 = Vec<short, 8>::type;
using B8 = Vec<unsigned char, 8>::type;
template <class V, int K> __attribute__((noinline)) static void narrow(const V *x, B8 *to)
{
    V shifted = *x >> K;
    *to = __builtin_convertvector(shifted, B8);
}
template <class V, int K> static void narrowed()
{
    V x = {0x1234, 0x7fff, (short)0x8000 & 0x7fff, 0xff, 0x100, 0x7f80, 1, 0x5a5a};
    x[2] = (short)0x8001;
    x[5] = (short)0xff80;
    B8 to = {};
    narrow<V, K>(&x, &to);
    for (int i = 0; i < 8; i++)
        if (to[i] != (unsigned char)(x[i] >> K)) {
            printf("narrowed by %d: lane %d\n", K, i);
            failures++;
        }
}
int main()
{
    Shifts<signed char, 16>::run();
    Shifts<unsigned char, 16>::run();
    Shifts<short, 8>::run();
    Shifts<unsigned short, 8>::run();
    Shifts<int, 4>::run();
    Shifts<unsigned, 4>::run();
    Shifts<long long, 2>::run();
    Shifts<unsigned long long, 2>::run();
    Shifts<int, 8>::run();
    Shifts<unsigned short, 16>::run();
    Shifts<short, 4>::run();
    narrowed<S8, 7>();
    narrowed<S8, 8>();
    narrowed<S8, 9>();
    narrowed<W8, 7>();
    narrowed<W8, 8>();
    printf("%d failures\n", failures);
    return failures != 0;
}

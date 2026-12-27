/* vectors put together of the lanes of one or two others (vir/pass/lane-moves.cpp), each against
   the lanes one by one: every form of the x86-64 lowering (shifts, unpacks, shuffles, joins),
   with its vectors read again after it, and what has no form.  -1: zero. */
extern "C" int printf(const char *, ...);
typedef unsigned char B16 __attribute__((vector_size(16)));
typedef unsigned short W8 __attribute__((vector_size(16)));
typedef int I4 __attribute__((vector_size(16)));
typedef float F4 __attribute__((vector_size(16)));
typedef long long L2 __attribute__((vector_size(16)));
typedef double D2 __attribute__((vector_size(16)));
static int bad;

template <typename V, typename L, int N, int I> static inline L lane(const V &a, const V &b)
{
    if constexpr (I < 0)
        return 0;
    else if constexpr (I < N)
        return a[I];
    else
        return b[I - N];
}
template <typename V, typename L, int N> struct Three {
    V made, first, second;
};
/* the result where the first vector is, where the second is, and beside both */
template <typename V, typename L, int N, int... I>
__attribute__((noinline)) V over(V a, V b)
{
    return V{lane<V, L, N, I>(a, b)...};
}
template <typename V, typename L, int N, int... I>
__attribute__((noinline)) V over_second(V b, V a)
{
    return V{lane<V, L, N, I>(a, b)...};
}
template <typename V, typename L, int N, int... I>
__attribute__((noinline)) Three<V, L, N> beside(const V &x, const V &y)
{
    V a = x + x, b = y + y;
    V made = {lane<V, L, N, I>(a, b)...};
    return {made + a, a, b};
}
/* the lanes copied as an initializer list is */
template <typename L, int N> struct Listed {
    alignas(16) L lanes[N];
    Listed(const L (&from)[N])
    {
        __builtin_memcpy(lanes, from, sizeof lanes);
    }
};
template <typename V, typename L, int N, int... I>
__attribute__((noinline)) void copied(const V &x, const V &y, V *to)
{
    V a = x, b = y, t;
    Listed<L, N> list({lane<V, L, N, I>(a, b)...});
    __builtin_memcpy(&t, list.lanes, sizeof t);
    *to += t;
}

template <typename V, typename L, int N, int... I> static void check(int line)
{
    static const int from[] = {I...};
    volatile int one = 1;
    V a, b, c;
    for (int i = 0; i < N; i++) {
        a[i] = L(i + one);
        b[i] = L(i + 40 + one);
        c[i] = L(i * 3 + one);
    }
    V r = over<V, L, N, I...>(a, b), s = over_second<V, L, N, I...>(b, a), t = c;
    Three<V, L, N> three = beside<V, L, N, I...>(a, b);
    copied<V, L, N, I...>(a, b, &t);
    for (int i = 0; i < N; i++) {
        L want = 0;
        if (from[i] >= N)
            want = L(from[i] - N + 41);
        else if (from[i] >= 0)
            want = L(from[i] + 1);
        if (r[i] != want || s[i] != want || t[i] != L(want + L(i * 3 + 1)) ||
            three.made[i] != L(2 * want + 2 * (i + 1)) || three.first[i] != L(2 * (i + 1)) ||
            three.second[i] != L(2 * (i + 41))) {
            printf("line %d lane %d\n", line, i);
            bad++;
        }
    }
}

int main()
{
    check<B16, unsigned char, 16, -1, 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14>(__LINE__);
    check<B16, unsigned char, 16, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, -1>(__LINE__);
    check<B16, unsigned char, 16, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16>(__LINE__);
    check<B16, unsigned char, 16, -1, -1, 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13>(__LINE__);
    check<B16, unsigned char, 16, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, -1, -1>(__LINE__);
    check<B16, unsigned char, 16, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17>(__LINE__);
    check<B16, unsigned char, 16, -1, -1, -1, 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12>(__LINE__);
    check<B16, unsigned char, 16, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, -1, -1, -1>(__LINE__);
    check<B16, unsigned char, 16, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18>(__LINE__);
    check<B16, unsigned char, 16, -1, -1, -1, -1, 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11>(__LINE__);
    check<B16, unsigned char, 16, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, -1, -1, -1, -1>(__LINE__);
    check<B16, unsigned char, 16, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19>(__LINE__);
    check<B16, unsigned char, 16, -1, -1, -1, -1, -1, 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10>(__LINE__);
    check<B16, unsigned char, 16, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, -1, -1, -1, -1, -1>(__LINE__);
    check<B16, unsigned char, 16, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20>(__LINE__);
    check<B16, unsigned char, 16, -1, -1, -1, -1, -1, -1, 0, 1, 2, 3, 4, 5, 6, 7, 8, 9>(__LINE__);
    check<B16, unsigned char, 16, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, -1, -1, -1, -1, -1, -1>(__LINE__);
    check<B16, unsigned char, 16, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21>(__LINE__);
    check<B16, unsigned char, 16, -1, -1, -1, -1, -1, -1, -1, 0, 1, 2, 3, 4, 5, 6, 7, 8>(__LINE__);
    check<B16, unsigned char, 16, 7, 8, 9, 10, 11, 12, 13, 14, 15, -1, -1, -1, -1, -1, -1, -1>(__LINE__);
    check<B16, unsigned char, 16, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22>(__LINE__);
    check<B16, unsigned char, 16, -1, -1, -1, -1, -1, -1, -1, -1, 0, 1, 2, 3, 4, 5, 6, 7>(__LINE__);
    check<B16, unsigned char, 16, 8, 9, 10, 11, 12, 13, 14, 15, -1, -1, -1, -1, -1, -1, -1, -1>(__LINE__);
    check<B16, unsigned char, 16, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23>(__LINE__);
    check<B16, unsigned char, 16, -1, -1, -1, -1, -1, -1, -1, -1, -1, 0, 1, 2, 3, 4, 5, 6>(__LINE__);
    check<B16, unsigned char, 16, 9, 10, 11, 12, 13, 14, 15, -1, -1, -1, -1, -1, -1, -1, -1, -1>(__LINE__);
    check<B16, unsigned char, 16, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23, 24>(__LINE__);
    check<B16, unsigned char, 16, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, 0, 1, 2, 3, 4, 5>(__LINE__);
    check<B16, unsigned char, 16, 10, 11, 12, 13, 14, 15, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1>(__LINE__);
    check<B16, unsigned char, 16, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23, 24, 25>(__LINE__);
    check<B16, unsigned char, 16, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, 0, 1, 2, 3, 4>(__LINE__);
    check<B16, unsigned char, 16, 11, 12, 13, 14, 15, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1>(__LINE__);
    check<B16, unsigned char, 16, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23, 24, 25, 26>(__LINE__);
    check<B16, unsigned char, 16, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, 0, 1, 2, 3>(__LINE__);
    check<B16, unsigned char, 16, 12, 13, 14, 15, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1>(__LINE__);
    check<B16, unsigned char, 16, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27>(__LINE__);
    check<B16, unsigned char, 16, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, 0, 1, 2>(__LINE__);
    check<B16, unsigned char, 16, 13, 14, 15, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1>(__LINE__);
    check<B16, unsigned char, 16, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27, 28>(__LINE__);
    check<B16, unsigned char, 16, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, 0, 1>(__LINE__);
    check<B16, unsigned char, 16, 14, 15, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1>(__LINE__);
    check<B16, unsigned char, 16, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29>(__LINE__);
    check<B16, unsigned char, 16, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, 0>(__LINE__);
    check<B16, unsigned char, 16, 15, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1>(__LINE__);
    check<B16, unsigned char, 16, 15, 16, 17, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30>(__LINE__);
    check<B16, unsigned char, 16, 0, 16, 1, 17, 2, 18, 3, 19, 4, 20, 5, 21, 6, 22, 7, 23>(__LINE__);
    check<B16, unsigned char, 16, 16, 0, 17, 1, 18, 2, 19, 3, 20, 4, 21, 5, 22, 6, 23, 7>(__LINE__);
    check<B16, unsigned char, 16, 0, -1, 1, -1, 2, -1, 3, -1, 4, -1, 5, -1, 6, -1, 7, -1>(__LINE__);
    check<B16, unsigned char, 16, -1, 0, -1, 1, -1, 2, -1, 3, -1, 4, -1, 5, -1, 6, -1, 7>(__LINE__);
    check<B16, unsigned char, 16, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7>(__LINE__);
    check<B16, unsigned char, 16, 8, 24, 9, 25, 10, 26, 11, 27, 12, 28, 13, 29, 14, 30, 15, 31>(__LINE__);
    check<B16, unsigned char, 16, 24, 8, 25, 9, 26, 10, 27, 11, 28, 12, 29, 13, 30, 14, 31, 15>(__LINE__);
    check<B16, unsigned char, 16, 8, -1, 9, -1, 10, -1, 11, -1, 12, -1, 13, -1, 14, -1, 15, -1>(__LINE__);
    check<B16, unsigned char, 16, -1, 8, -1, 9, -1, 10, -1, 11, -1, 12, -1, 13, -1, 14, -1, 15>(__LINE__);
    check<B16, unsigned char, 16, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13, 14, 14, 15, 15>(__LINE__);
    check<B16, unsigned char, 16, 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15>(__LINE__);
    check<B16, unsigned char, 16, 16, 17, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31>(__LINE__);
    check<B16, unsigned char, 16, 15, 14, 13, 12, 11, 10, 9, 8, 7, 6, 5, 4, 3, 2, 1, 0>(__LINE__);
    check<B16, unsigned char, 16, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1>(__LINE__);
    check<B16, unsigned char, 16, 28, 22, 16, 7, 10, -1, 20, 31, 28, 4, 20, 1, 23, 9, 27, 26>(__LINE__);
    check<B16, unsigned char, 16, 9, 9, 14, 2, 6, 7, 31, 3, 23, 5, 17, 12, 13, 25, 4, 16>(__LINE__);
    check<B16, unsigned char, 16, 12, 24, 16, 20, 1, 11, -1, 25, 2, 23, 30, 7, 0, 14, 26, 6>(__LINE__);
    check<B16, unsigned char, 16, -1, 6, 11, 11, 20, -1, 4, 7, 0, 31, 4, 30, 11, 25, 3, 24>(__LINE__);
    check<B16, unsigned char, 16, 11, 4, 8, 10, 1, 2, 16, 8, 16, 1, 6, 24, 14, 9, 31, 1>(__LINE__);
    check<B16, unsigned char, 16, 22, 4, 21, 6, 22, 27, 12, 24, 11, 0, 23, 20, -1, 26, 6, 12>(__LINE__);
    check<B16, unsigned char, 16, 13, 27, 16, 19, 4, 18, 17, 5, 2, 0, 23, 26, 30, 21, 14, 3>(__LINE__);
    check<B16, unsigned char, 16, 26, 13, 5, 24, 31, 22, 22, 7, 17, 9, 15, 0, 2, 10, 15, 9>(__LINE__);
    check<B16, unsigned char, 16, 6, 8, -1, 2, 2, 27, 12, 23, 17, -1, 21, 17, 8, 29, 16, 7>(__LINE__);
    check<B16, unsigned char, 16, 4, 17, 6, 3, 25, 27, 8, 23, 9, 16, 30, 21, 5, 2, 16, 7>(__LINE__);
    check<B16, unsigned char, 16, 10, 4, 9, 13, -1, 11, 10, 29, 28, 23, 4, 10, 29, 15, 3, 0>(__LINE__);
    check<B16, unsigned char, 16, 26, 18, 3, 18, 3, 13, 7, 5, 5, 30, 28, 2, 30, 2, 0, 22>(__LINE__);
    check<W8, unsigned short, 8, -1, 0, 1, 2, 3, 4, 5, 6>(__LINE__);
    check<W8, unsigned short, 8, 1, 2, 3, 4, 5, 6, 7, -1>(__LINE__);
    check<W8, unsigned short, 8, 1, 2, 3, 4, 5, 6, 7, 8>(__LINE__);
    check<W8, unsigned short, 8, -1, -1, 0, 1, 2, 3, 4, 5>(__LINE__);
    check<W8, unsigned short, 8, 2, 3, 4, 5, 6, 7, -1, -1>(__LINE__);
    check<W8, unsigned short, 8, 2, 3, 4, 5, 6, 7, 8, 9>(__LINE__);
    check<W8, unsigned short, 8, -1, -1, -1, 0, 1, 2, 3, 4>(__LINE__);
    check<W8, unsigned short, 8, 3, 4, 5, 6, 7, -1, -1, -1>(__LINE__);
    check<W8, unsigned short, 8, 3, 4, 5, 6, 7, 8, 9, 10>(__LINE__);
    check<W8, unsigned short, 8, -1, -1, -1, -1, 0, 1, 2, 3>(__LINE__);
    check<W8, unsigned short, 8, 4, 5, 6, 7, -1, -1, -1, -1>(__LINE__);
    check<W8, unsigned short, 8, 4, 5, 6, 7, 8, 9, 10, 11>(__LINE__);
    check<W8, unsigned short, 8, -1, -1, -1, -1, -1, 0, 1, 2>(__LINE__);
    check<W8, unsigned short, 8, 5, 6, 7, -1, -1, -1, -1, -1>(__LINE__);
    check<W8, unsigned short, 8, 5, 6, 7, 8, 9, 10, 11, 12>(__LINE__);
    check<W8, unsigned short, 8, -1, -1, -1, -1, -1, -1, 0, 1>(__LINE__);
    check<W8, unsigned short, 8, 6, 7, -1, -1, -1, -1, -1, -1>(__LINE__);
    check<W8, unsigned short, 8, 6, 7, 8, 9, 10, 11, 12, 13>(__LINE__);
    check<W8, unsigned short, 8, -1, -1, -1, -1, -1, -1, -1, 0>(__LINE__);
    check<W8, unsigned short, 8, 7, -1, -1, -1, -1, -1, -1, -1>(__LINE__);
    check<W8, unsigned short, 8, 7, 8, 9, 10, 11, 12, 13, 14>(__LINE__);
    check<W8, unsigned short, 8, 0, 8, 1, 9, 2, 10, 3, 11>(__LINE__);
    check<W8, unsigned short, 8, 8, 0, 9, 1, 10, 2, 11, 3>(__LINE__);
    check<W8, unsigned short, 8, 0, -1, 1, -1, 2, -1, 3, -1>(__LINE__);
    check<W8, unsigned short, 8, -1, 0, -1, 1, -1, 2, -1, 3>(__LINE__);
    check<W8, unsigned short, 8, 0, 0, 1, 1, 2, 2, 3, 3>(__LINE__);
    check<W8, unsigned short, 8, 4, 12, 5, 13, 6, 14, 7, 15>(__LINE__);
    check<W8, unsigned short, 8, 12, 4, 13, 5, 14, 6, 15, 7>(__LINE__);
    check<W8, unsigned short, 8, 4, -1, 5, -1, 6, -1, 7, -1>(__LINE__);
    check<W8, unsigned short, 8, -1, 4, -1, 5, -1, 6, -1, 7>(__LINE__);
    check<W8, unsigned short, 8, 4, 4, 5, 5, 6, 6, 7, 7>(__LINE__);
    check<W8, unsigned short, 8, 0, 1, 2, 3, 4, 5, 6, 7>(__LINE__);
    check<W8, unsigned short, 8, 8, 9, 10, 11, 12, 13, 14, 15>(__LINE__);
    check<W8, unsigned short, 8, 7, 6, 5, 4, 3, 2, 1, 0>(__LINE__);
    check<W8, unsigned short, 8, -1, -1, -1, -1, -1, -1, -1, -1>(__LINE__);
    check<W8, unsigned short, 8, 1, 3, 1, 2, 7, 5, 4, 4>(__LINE__);
    check<W8, unsigned short, 8, 0, 3, 3, 0, 4, 5, 4, 5>(__LINE__);
    check<W8, unsigned short, 8, 0, 0, 0, 2, 7, 7, 4, 4>(__LINE__);
    check<W8, unsigned short, 8, 2, 0, 2, 0, 7, 7, 5, 7>(__LINE__);
    check<W8, unsigned short, 8, 3, 1, 0, 2, 5, 7, 5, 5>(__LINE__);
    check<W8, unsigned short, 8, 1, 0, 0, 0, 4, 4, 4, 6>(__LINE__);
    check<W8, unsigned short, 8, 0, 0, 3, 1, 6, 4, 5, 4>(__LINE__);
    check<W8, unsigned short, 8, 2, 1, 0, 3, 6, 4, 4, 7>(__LINE__);
    check<W8, unsigned short, 8, 0, 2, 3, 2, 5, 4, 6, 5>(__LINE__);
    check<W8, unsigned short, 8, 2, 0, 1, 2, 7, 4, 6, 4>(__LINE__);
    check<W8, unsigned short, 8, 0, 2, 3, 1, 7, 6, 7, 6>(__LINE__);
    check<W8, unsigned short, 8, 3, 3, 1, 0, 6, 6, 7, 7>(__LINE__);
    check<W8, unsigned short, 8, 3, 3, 3, 1, 6, 7, 4, 6>(__LINE__);
    check<W8, unsigned short, 8, 0, 1, 2, 0, 5, 5, 6, 5>(__LINE__);
    check<W8, unsigned short, 8, 0, 2, 3, 3, 5, 6, 4, 4>(__LINE__);
    check<W8, unsigned short, 8, 3, 3, 1, 2, 4, 7, 4, 6>(__LINE__);
    check<W8, unsigned short, 8, 1, 0, 1, 0, 6, 4, 4, 5>(__LINE__);
    check<W8, unsigned short, 8, 2, 1, 0, 3, 7, 7, 5, 6>(__LINE__);
    check<W8, unsigned short, 8, 2, 2, 1, 2, 7, 5, 5, 5>(__LINE__);
    check<W8, unsigned short, 8, 0, 2, 0, 2, 7, 7, 4, 6>(__LINE__);
    check<W8, unsigned short, 8, 2, 1, 3, 3, 5, 5, 6, 5>(__LINE__);
    check<W8, unsigned short, 8, 2, 0, 2, 2, 4, 5, 4, 7>(__LINE__);
    check<W8, unsigned short, 8, 1, 2, 1, 1, 7, 5, 5, 7>(__LINE__);
    check<W8, unsigned short, 8, 0, 0, 2, 3, 6, 4, 6, 7>(__LINE__);
    check<W8, unsigned short, 8, 13, 12, 5, 2, 4, 1, 10, 7>(__LINE__);
    check<W8, unsigned short, 8, 6, 14, 15, 4, 15, -1, 9, 6>(__LINE__);
    check<W8, unsigned short, 8, 4, -1, 0, 5, 9, 8, 3, 9>(__LINE__);
    check<W8, unsigned short, 8, 8, 11, 0, 1, 11, 6, 13, 13>(__LINE__);
    check<W8, unsigned short, 8, 0, 9, 4, 3, 5, 15, 11, 15>(__LINE__);
    check<W8, unsigned short, 8, 3, 11, 0, 11, 3, 8, 12, 14>(__LINE__);
    check<W8, unsigned short, 8, 4, 2, 15, 14, 15, 7, 7, 10>(__LINE__);
    check<W8, unsigned short, 8, 10, -1, 5, 0, 15, 13, 8, 2>(__LINE__);
    check<W8, unsigned short, 8, 5, -1, 5, 13, 2, 7, 8, 8>(__LINE__);
    check<W8, unsigned short, 8, 6, -1, 4, 12, 7, 10, 10, 9>(__LINE__);
    check<W8, unsigned short, 8, 4, -1, 3, 5, 1, 0, 5, -1>(__LINE__);
    check<W8, unsigned short, 8, 7, 13, 10, 10, 1, 2, 12, 12>(__LINE__);
    check<I4, int, 4, -1, 0, 1, 2>(__LINE__);
    check<I4, int, 4, 1, 2, 3, -1>(__LINE__);
    check<I4, int, 4, 1, 2, 3, 4>(__LINE__);
    check<I4, int, 4, -1, -1, 0, 1>(__LINE__);
    check<I4, int, 4, 2, 3, -1, -1>(__LINE__);
    check<I4, int, 4, 2, 3, 4, 5>(__LINE__);
    check<I4, int, 4, -1, -1, -1, 0>(__LINE__);
    check<I4, int, 4, 3, -1, -1, -1>(__LINE__);
    check<I4, int, 4, 3, 4, 5, 6>(__LINE__);
    check<I4, int, 4, 0, 4, 1, 5>(__LINE__);
    check<I4, int, 4, 4, 0, 5, 1>(__LINE__);
    check<I4, int, 4, 0, -1, 1, -1>(__LINE__);
    check<I4, int, 4, -1, 0, -1, 1>(__LINE__);
    check<I4, int, 4, 0, 0, 1, 1>(__LINE__);
    check<I4, int, 4, 2, 6, 3, 7>(__LINE__);
    check<I4, int, 4, 6, 2, 7, 3>(__LINE__);
    check<I4, int, 4, 2, -1, 3, -1>(__LINE__);
    check<I4, int, 4, -1, 2, -1, 3>(__LINE__);
    check<I4, int, 4, 2, 2, 3, 3>(__LINE__);
    check<I4, int, 4, 0, 1, 2, 3>(__LINE__);
    check<I4, int, 4, 4, 5, 6, 7>(__LINE__);
    check<I4, int, 4, 3, 2, 1, 0>(__LINE__);
    check<I4, int, 4, -1, -1, -1, -1>(__LINE__);
    check<I4, int, 4, 1, 0, 1, 1>(__LINE__);
    check<I4, int, 4, 3, 2, 1, 2>(__LINE__);
    check<I4, int, 4, 3, 0, 1, 2>(__LINE__);
    check<I4, int, 4, 2, 3, 2, 2>(__LINE__);
    check<I4, int, 4, 3, 3, 0, 0>(__LINE__);
    check<I4, int, 4, 2, 1, 3, 2>(__LINE__);
    check<I4, int, 4, 2, 3, 2, 0>(__LINE__);
    check<I4, int, 4, 3, 1, 0, 0>(__LINE__);
    check<I4, int, 4, 2, 3, 3, 0>(__LINE__);
    check<I4, int, 4, 2, 3, 0, 3>(__LINE__);
    check<I4, int, 4, 2, 1, 3, 1>(__LINE__);
    check<I4, int, 4, 0, 1, 2, 0>(__LINE__);
    check<I4, int, 4, 0, 0, 1, 3>(__LINE__);
    check<I4, int, 4, 0, 3, 2, 1>(__LINE__);
    check<I4, int, 4, 0, 2, 1, 3>(__LINE__);
    check<I4, int, 4, 1, 1, 2, 3>(__LINE__);
    check<I4, int, 4, 2, 3, 2, 3>(__LINE__);
    check<I4, int, 4, 0, 3, 0, 0>(__LINE__);
    check<I4, int, 4, 3, 2, 0, 3>(__LINE__);
    check<I4, int, 4, 1, 1, 3, 3>(__LINE__);
    check<I4, int, 4, 3, 0, 0, 2>(__LINE__);
    check<I4, int, 4, 3, 0, 2, 1>(__LINE__);
    check<I4, int, 4, 2, 0, 2, 3>(__LINE__);
    check<I4, int, 4, 2, 2, 1, 1>(__LINE__);
    check<I4, int, 4, 2, 2, 6, 7>(__LINE__);
    check<I4, int, 4, 0, 2, 6, 4>(__LINE__);
    check<I4, int, 4, 2, 2, 4, 7>(__LINE__);
    check<I4, int, 4, 3, 0, 6, 7>(__LINE__);
    check<I4, int, 4, 1, 3, 6, 7>(__LINE__);
    check<I4, int, 4, 3, 0, 5, 5>(__LINE__);
    check<I4, int, 4, 0, 0, 4, 4>(__LINE__);
    check<I4, int, 4, 2, 0, 7, 6>(__LINE__);
    check<I4, int, 4, 0, 3, 5, 5>(__LINE__);
    check<I4, int, 4, 0, 2, 4, 4>(__LINE__);
    check<I4, int, 4, 1, 2, 6, 6>(__LINE__);
    check<I4, int, 4, 1, 1, 5, 7>(__LINE__);
    check<I4, int, 4, 1, 3, 4, 6>(__LINE__);
    check<I4, int, 4, 2, 1, 5, 4>(__LINE__);
    check<I4, int, 4, 3, 1, 7, 7>(__LINE__);
    check<I4, int, 4, 4, 4, 3, 3>(__LINE__);
    check<I4, int, 4, 6, 5, 1, 2>(__LINE__);
    check<I4, int, 4, 5, 6, 0, 0>(__LINE__);
    check<I4, int, 4, 4, 4, 2, 3>(__LINE__);
    check<I4, int, 4, 6, 5, 3, 0>(__LINE__);
    check<I4, int, 4, 7, 6, 2, 1>(__LINE__);
    check<I4, int, 4, 6, 4, 2, 1>(__LINE__);
    check<I4, int, 4, -1, 2, 1, -1>(__LINE__);
    check<I4, int, 4, 1, 0, 5, 1>(__LINE__);
    check<I4, int, 4, 5, 3, 6, 0>(__LINE__);
    check<I4, int, 4, 5, 1, 3, 0>(__LINE__);
    check<I4, int, 4, 7, 1, 1, 6>(__LINE__);
    check<I4, int, 4, 7, 3, -1, 4>(__LINE__);
    check<I4, int, 4, 0, 3, 0, -1>(__LINE__);
    check<I4, int, 4, 2, 6, 7, 1>(__LINE__);
    check<I4, int, 4, 7, 4, 3, 2>(__LINE__);
    check<I4, int, 4, 1, 4, -1, 2>(__LINE__);
    check<I4, int, 4, 0, 2, -1, 5>(__LINE__);
    check<I4, int, 4, -1, 6, -1, -1>(__LINE__);
    check<F4, float, 4, -1, 0, 1, 2>(__LINE__);
    check<F4, float, 4, 1, 2, 3, -1>(__LINE__);
    check<F4, float, 4, 1, 2, 3, 4>(__LINE__);
    check<F4, float, 4, -1, -1, 0, 1>(__LINE__);
    check<F4, float, 4, 2, 3, -1, -1>(__LINE__);
    check<F4, float, 4, 2, 3, 4, 5>(__LINE__);
    check<F4, float, 4, -1, -1, -1, 0>(__LINE__);
    check<F4, float, 4, 3, -1, -1, -1>(__LINE__);
    check<F4, float, 4, 3, 4, 5, 6>(__LINE__);
    check<F4, float, 4, 0, 4, 1, 5>(__LINE__);
    check<F4, float, 4, 4, 0, 5, 1>(__LINE__);
    check<F4, float, 4, 0, -1, 1, -1>(__LINE__);
    check<F4, float, 4, -1, 0, -1, 1>(__LINE__);
    check<F4, float, 4, 0, 0, 1, 1>(__LINE__);
    check<F4, float, 4, 2, 6, 3, 7>(__LINE__);
    check<F4, float, 4, 6, 2, 7, 3>(__LINE__);
    check<F4, float, 4, 2, -1, 3, -1>(__LINE__);
    check<F4, float, 4, -1, 2, -1, 3>(__LINE__);
    check<F4, float, 4, 2, 2, 3, 3>(__LINE__);
    check<F4, float, 4, 0, 1, 2, 3>(__LINE__);
    check<F4, float, 4, 4, 5, 6, 7>(__LINE__);
    check<F4, float, 4, 3, 2, 1, 0>(__LINE__);
    check<F4, float, 4, -1, -1, -1, -1>(__LINE__);
    check<F4, float, 4, 1, 2, 2, 0>(__LINE__);
    check<F4, float, 4, 3, 1, 1, 0>(__LINE__);
    check<F4, float, 4, 0, 0, 1, 2>(__LINE__);
    check<F4, float, 4, 0, 3, 1, 2>(__LINE__);
    check<F4, float, 4, 2, 0, 2, 2>(__LINE__);
    check<F4, float, 4, 1, 0, 0, 2>(__LINE__);
    check<F4, float, 4, 0, 1, 2, 0>(__LINE__);
    check<F4, float, 4, 2, 1, 1, 0>(__LINE__);
    check<F4, float, 4, 0, 3, 0, 2>(__LINE__);
    check<F4, float, 4, 0, 1, 1, 1>(__LINE__);
    check<F4, float, 4, 3, 3, 2, 3>(__LINE__);
    check<F4, float, 4, 3, 1, 1, 3>(__LINE__);
    check<F4, float, 4, 2, 3, 0, 3>(__LINE__);
    check<F4, float, 4, 1, 1, 3, 1>(__LINE__);
    check<F4, float, 4, 3, 0, 3, 2>(__LINE__);
    check<F4, float, 4, 1, 2, 3, 0>(__LINE__);
    check<F4, float, 4, 0, 1, 0, 2>(__LINE__);
    check<F4, float, 4, 0, 2, 2, 0>(__LINE__);
    check<F4, float, 4, 2, 3, 3, 1>(__LINE__);
    check<F4, float, 4, 3, 1, 2, 3>(__LINE__);
    check<F4, float, 4, 2, 2, 1, 1>(__LINE__);
    check<F4, float, 4, 0, 0, 0, 2>(__LINE__);
    check<F4, float, 4, 0, 3, 3, 2>(__LINE__);
    check<F4, float, 4, 0, 2, 1, 3>(__LINE__);
    check<F4, float, 4, 2, 0, 4, 6>(__LINE__);
    check<F4, float, 4, 3, 1, 4, 6>(__LINE__);
    check<F4, float, 4, 3, 0, 5, 7>(__LINE__);
    check<F4, float, 4, 0, 2, 4, 7>(__LINE__);
    check<F4, float, 4, 0, 3, 4, 6>(__LINE__);
    check<F4, float, 4, 2, 1, 4, 7>(__LINE__);
    check<F4, float, 4, 1, 3, 5, 4>(__LINE__);
    check<F4, float, 4, 2, 3, 7, 6>(__LINE__);
    check<F4, float, 4, 2, 0, 7, 6>(__LINE__);
    check<F4, float, 4, 3, 0, 6, 5>(__LINE__);
    check<F4, float, 4, 1, 0, 7, 6>(__LINE__);
    check<F4, float, 4, 3, 0, 6, 7>(__LINE__);
    check<F4, float, 4, 3, 1, 6, 7>(__LINE__);
    check<F4, float, 4, 1, 2, 4, 6>(__LINE__);
    check<F4, float, 4, 0, 3, 6, 6>(__LINE__);
    check<F4, float, 4, 3, 1, 7, 5>(__LINE__);
    check<F4, float, 4, 6, 7, 2, 2>(__LINE__);
    check<F4, float, 4, 5, 4, 0, 0>(__LINE__);
    check<F4, float, 4, 7, 6, 1, 0>(__LINE__);
    check<F4, float, 4, 5, 5, 2, 1>(__LINE__);
    check<F4, float, 4, 6, 4, 1, 2>(__LINE__);
    check<F4, float, 4, 4, 5, 0, 0>(__LINE__);
    check<F4, float, 4, 5, 5, 3, 1>(__LINE__);
    check<F4, float, 4, 4, 6, 0, 3>(__LINE__);
    check<F4, float, 4, -1, 3, 2, 7>(__LINE__);
    check<F4, float, 4, 6, 2, 1, 4>(__LINE__);
    check<F4, float, 4, 4, 3, -1, -1>(__LINE__);
    check<F4, float, 4, 4, 3, 0, -1>(__LINE__);
    check<F4, float, 4, 0, 0, 1, 3>(__LINE__);
    check<F4, float, 4, 2, 7, -1, 6>(__LINE__);
    check<F4, float, 4, 4, 6, 0, 5>(__LINE__);
    check<F4, float, 4, 2, 1, 7, 4>(__LINE__);
    check<F4, float, 4, -1, 7, 0, -1>(__LINE__);
    check<F4, float, 4, 7, 7, -1, -1>(__LINE__);
    check<F4, float, 4, 0, 4, 0, 4>(__LINE__);
    check<L2, long long, 2, -1, 0>(__LINE__);
    check<L2, long long, 2, 1, -1>(__LINE__);
    check<L2, long long, 2, 1, 2>(__LINE__);
    check<L2, long long, 2, 0, 2>(__LINE__);
    check<L2, long long, 2, 2, 0>(__LINE__);
    check<L2, long long, 2, 0, -1>(__LINE__);
    check<L2, long long, 2, 0, 0>(__LINE__);
    check<L2, long long, 2, 1, 3>(__LINE__);
    check<L2, long long, 2, 3, 1>(__LINE__);
    check<L2, long long, 2, -1, 1>(__LINE__);
    check<L2, long long, 2, 1, 1>(__LINE__);
    check<L2, long long, 2, 0, 1>(__LINE__);
    check<L2, long long, 2, 2, 3>(__LINE__);
    check<L2, long long, 2, 1, 0>(__LINE__);
    check<L2, long long, 2, -1, -1>(__LINE__);
    check<L2, long long, 2, 3, -1>(__LINE__);
    check<L2, long long, 2, 0, 3>(__LINE__);
    check<L2, long long, 2, -1, 3>(__LINE__);
    check<L2, long long, 2, 3, 2>(__LINE__);
    check<D2, double, 2, -1, 0>(__LINE__);
    check<D2, double, 2, 1, -1>(__LINE__);
    check<D2, double, 2, 1, 2>(__LINE__);
    check<D2, double, 2, 0, 2>(__LINE__);
    check<D2, double, 2, 2, 0>(__LINE__);
    check<D2, double, 2, 0, -1>(__LINE__);
    check<D2, double, 2, 0, 0>(__LINE__);
    check<D2, double, 2, 1, 3>(__LINE__);
    check<D2, double, 2, 3, 1>(__LINE__);
    check<D2, double, 2, -1, 1>(__LINE__);
    check<D2, double, 2, 1, 1>(__LINE__);
    check<D2, double, 2, 0, 1>(__LINE__);
    check<D2, double, 2, 2, 3>(__LINE__);
    check<D2, double, 2, 1, 0>(__LINE__);
    check<D2, double, 2, -1, -1>(__LINE__);
    check<D2, double, 2, 2, -1>(__LINE__);
    check<D2, double, 2, -1, 3>(__LINE__);
    check<D2, double, 2, 3, -1>(__LINE__);
    check<D2, double, 2, 3, 0>(__LINE__);
    printf("%d bad\n", bad);
    return bad != 0;
}

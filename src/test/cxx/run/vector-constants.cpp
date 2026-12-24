/* vectors of constants (vir/pass/vector-constants.cpp): what is loaded is what was written, for
   each width and lane type, in loops, inlined into one function, and more of them than a
   function's pool of constants holds */
template <typename L, int N> using Vec __attribute__((vector_size(sizeof(L) * N))) = L;
extern "C" int printf(const char *, ...);
static int bad;

template <typename V, typename L> static void same(const V &v, const L *want, int line)
{
    L got[sizeof(V) / sizeof(L)];
    __builtin_memcpy(got, &v, sizeof v);
    for (unsigned i = 0; i < sizeof(V) / sizeof(L); i++)
        if (got[i] != want[i]) {
            printf("line %d lane %u\n", line, i);
            bad++;
        }
}

/* K's own constant, in every width: inlined 100 times into one function */
template <int K> static inline __attribute__((always_inline)) unsigned long long own()
{
    Vec<int, 4> a = {K, K + 1, K + 2, K + 3};
    Vec<long long, 2> b = {K, ~(long long)K};
    Vec<int, 4> s = a + (Vec<int, 4>)b;
    unsigned long long r = 0;
    for (int i = 0; i < 4; i++)
        r = r * 31 + unsigned(s[i]);
    return r;
}
template <int K> static __attribute__((noinline)) unsigned long long own_alone(volatile int *zero)
{
    int k = K + *zero;
    int a[4] = {k, k + 1, k + 2, k + 3};
    int b[4] = {k, k >> 31, ~k, ~k >> 31};
    unsigned long long r = 0;
    for (int i = 0; i < 4; i++)
        r = r * 31 + unsigned(a[i] + b[i]);
    return r;
}
template <int... K> struct List {};
template <int N, int... K> struct Up : Up<N - 1, N - 1, K...> {};
template <int... K> struct Up<0, K...> { using type = List<K...>; };
template <int... K> static __attribute__((noinline)) unsigned long long many(List<K...>)
{
    return (own<K>() ^ ...);
}
template <int... K> static unsigned long long many_alone(volatile int *zero, List<K...>)
{
    return (own_alone<K>(zero) ^ ...);
}

static __attribute__((noinline)) Vec<int, 4> looped(int n)
{
    Vec<int, 4> sum = {0, 0, 0, 0};
    for (int i = 0; i < n; i++) {
        Vec<int, 4> step = {1, -2, 3, -4};
        step[i & 3] = i; /* (no constant any more) */
        sum += step;
        sum ^= Vec<int, 4>{5, 6, 7, 8};
    }
    return sum;
}

int main()
{
    {
        static const signed char want[] = {2, 55, 127, -1, 1, -1, 1, -128};
        same(Vec<signed char, 8>{2, 55, 127, -1, 1, -1, 1, -128}, want, __LINE__);
    }
    {
        static const signed char want[] = {-128, -128, -128, -128, -128, -128, -128, -128};
        same(Vec<signed char, 8>{-128, -128, -128, -128, -128, -128, -128, -128}, want, __LINE__);
    }
    {
        static const signed char want[] = {0, 0, 0, 0, 0, 0, 0, 0};
        same(Vec<signed char, 8>{0, 0, 0, 0, 0, 0, 0, 0}, want, __LINE__);
    }
    {
        static const signed char want[] = {127, 1, 127, 1, 127, 1, 127, 1};
        same(Vec<signed char, 8>{127, 1, 127, 1, 127, 1, 127, 1}, want, __LINE__);
    }
    {
        static const signed char want[] = {1, 1, 1, 0, 1, 1, -1, 1, 1, 127, 0, 127, 1, 0, -1, -128};
        same(Vec<signed char, 16>{1, 1, 1, 0, 1, 1, -1, 1, 1, 127, 0, 127, 1, 0, -1, -128}, want, __LINE__);
    }
    {
        static const signed char want[] = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
        same(Vec<signed char, 16>{0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0}, want, __LINE__);
    }
    {
        static const signed char want[] = {-1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
        same(Vec<signed char, 16>{-1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0}, want, __LINE__);
    }
    {
        static const signed char want[] = {127, 1, 127, 1, 127, 1, 127, 1, 127, 1, 127, 1, 127, 1, 127, 1};
        same(Vec<signed char, 16>{127, 1, 127, 1, 127, 1, 127, 1, 127, 1, 127, 1, 127, 1, 127, 1}, want, __LINE__);
    }
    {
        static const signed char want[] = {127, 0, 0, 127, -128, -1, -128, 127, -105, -128, 0, 127, -128, -128, 127, -128, -1, 127, 1, -128, 1, -1, -1, -1, 0, -52, 127, -46, 0, 0, -7, -1};
        same(Vec<signed char, 32>{127, 0, 0, 127, -128, -1, -128, 127, -105, -128, 0, 127, -128, -128, 127, -128, -1, 127, 1, -128, 1, -1, -1, -1, 0, -52, 127, -46, 0, 0, -7, -1}, want, __LINE__);
    }
    {
        static const signed char want[] = {105, 105, 105, 105, 105, 105, 105, 105, 105, 105, 105, 105, 105, 105, 105, 105, 105, 105, 105, 105, 105, 105, 105, 105, 105, 105, 105, 105, 105, 105, 105, 105};
        same(Vec<signed char, 32>{105, 105, 105, 105, 105, 105, 105, 105, 105, 105, 105, 105, 105, 105, 105, 105, 105, 105, 105, 105, 105, 105, 105, 105, 105, 105, 105, 105, 105, 105, 105, 105}, want, __LINE__);
    }
    {
        static const signed char want[] = {1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
        same(Vec<signed char, 32>{1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0}, want, __LINE__);
    }
    {
        static const signed char want[] = {-100, 127, -100, 127, -100, 127, -100, 127, -100, 127, -100, 127, -100, 127, -100, 127, -100, 127, -100, 127, -100, 127, -100, 127, -100, 127, -100, 127, -100, 127, -100, 127};
        same(Vec<signed char, 32>{-100, 127, -100, 127, -100, 127, -100, 127, -100, 127, -100, 127, -100, 127, -100, 127, -100, 127, -100, 127, -100, 127, -100, 127, -100, 127, -100, 127, -100, 127, -100, 127}, want, __LINE__);
    }
    {
        static const signed char want[] = {1, -62, -61, 0, 127, 1, 127, 1, -128, -128, 127, 127, -1, 127, 0, -128, -37, -1, 0, -1, 0, 54, -1, -128, 127, 7, -1, -128, 127, -1, 127, -128, -1, 12, 48, -1, -40, -1, -128, -128, 1, 127, 16, -88, 1, -1, 10, 1, -128, -128, 1, -36, 127, 1, 1, -1, 127, -128, 127, -1, 66, -128, 1, 0};
        same(Vec<signed char, 64>{1, -62, -61, 0, 127, 1, 127, 1, -128, -128, 127, 127, -1, 127, 0, -128, -37, -1, 0, -1, 0, 54, -1, -128, 127, 7, -1, -128, 127, -1, 127, -128, -1, 12, 48, -1, -40, -1, -128, -128, 1, 127, 16, -88, 1, -1, 10, 1, -128, -128, 1, -36, 127, 1, 1, -1, 127, -128, 127, -1, 66, -128, 1, 0}, want, __LINE__);
    }
    {
        static const signed char want[] = {127, 127, 127, 127, 127, 127, 127, 127, 127, 127, 127, 127, 127, 127, 127, 127, 127, 127, 127, 127, 127, 127, 127, 127, 127, 127, 127, 127, 127, 127, 127, 127, 127, 127, 127, 127, 127, 127, 127, 127, 127, 127, 127, 127, 127, 127, 127, 127, 127, 127, 127, 127, 127, 127, 127, 127, 127, 127, 127, 127, 127, 127, 127, 127};
        same(Vec<signed char, 64>{127, 127, 127, 127, 127, 127, 127, 127, 127, 127, 127, 127, 127, 127, 127, 127, 127, 127, 127, 127, 127, 127, 127, 127, 127, 127, 127, 127, 127, 127, 127, 127, 127, 127, 127, 127, 127, 127, 127, 127, 127, 127, 127, 127, 127, 127, 127, 127, 127, 127, 127, 127, 127, 127, 127, 127, 127, 127, 127, 127, 127, 127, 127, 127}, want, __LINE__);
    }
    {
        static const signed char want[] = {127, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
        same(Vec<signed char, 64>{127, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0}, want, __LINE__);
    }
    {
        static const signed char want[] = {-70, 0, -70, 0, -70, 0, -70, 0, -70, 0, -70, 0, -70, 0, -70, 0, -70, 0, -70, 0, -70, 0, -70, 0, -70, 0, -70, 0, -70, 0, -70, 0, -70, 0, -70, 0, -70, 0, -70, 0, -70, 0, -70, 0, -70, 0, -70, 0, -70, 0, -70, 0, -70, 0, -70, 0, -70, 0, -70, 0, -70, 0, -70, 0};
        same(Vec<signed char, 64>{-70, 0, -70, 0, -70, 0, -70, 0, -70, 0, -70, 0, -70, 0, -70, 0, -70, 0, -70, 0, -70, 0, -70, 0, -70, 0, -70, 0, -70, 0, -70, 0, -70, 0, -70, 0, -70, 0, -70, 0, -70, 0, -70, 0, -70, 0, -70, 0, -70, 0, -70, 0, -70, 0, -70, 0, -70, 0, -70, 0, -70, 0, -70, 0}, want, __LINE__);
    }
    {
        static const short want[] = {0, 5935, 11714, -1};
        same(Vec<short, 4>{0, 5935, 11714, -1}, want, __LINE__);
    }
    {
        static const short want[] = {-1, -1, -1, -1};
        same(Vec<short, 4>{-1, -1, -1, -1}, want, __LINE__);
    }
    {
        static const short want[] = {20872, 0, 0, 0};
        same(Vec<short, 4>{20872, 0, 0, 0}, want, __LINE__);
    }
    {
        static const short want[] = {-1, 0, -1, 0};
        same(Vec<short, 4>{-1, 0, -1, 0}, want, __LINE__);
    }
    {
        static const short want[] = {17399, 0, -15338, -1, -1, -1, -1, -1};
        same(Vec<short, 8>{17399, 0, -15338, -1, -1, -1, -1, -1}, want, __LINE__);
    }
    {
        static const short want[] = {0, 0, 0, 0, 0, 0, 0, 0};
        same(Vec<short, 8>{0, 0, 0, 0, 0, 0, 0, 0}, want, __LINE__);
    }
    {
        static const short want[] = {-1, 0, 0, 0, 0, 0, 0, 0};
        same(Vec<short, 8>{-1, 0, 0, 0, 0, 0, 0, 0}, want, __LINE__);
    }
    {
        static const short want[] = {30090, -1, 30090, -1, 30090, -1, 30090, -1};
        same(Vec<short, 8>{30090, -1, 30090, -1, 30090, -1, 30090, -1}, want, __LINE__);
    }
    {
        static const short want[] = {-11924, 1287, -1, -1, -1, -1, 0, 0, -16793, 0, 0, -1, -1, 0, 0, -1};
        same(Vec<short, 16>{-11924, 1287, -1, -1, -1, -1, 0, 0, -16793, 0, 0, -1, -1, 0, 0, -1}, want, __LINE__);
    }
    {
        static const short want[] = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
        same(Vec<short, 16>{0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0}, want, __LINE__);
    }
    {
        static const short want[] = {-1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
        same(Vec<short, 16>{-1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0}, want, __LINE__);
    }
    {
        static const short want[] = {31754, 29442, 31754, 29442, 31754, 29442, 31754, 29442, 31754, 29442, 31754, 29442, 31754, 29442, 31754, 29442};
        same(Vec<short, 16>{31754, 29442, 31754, 29442, 31754, 29442, 31754, 29442, 31754, 29442, 31754, 29442, 31754, 29442, 31754, 29442}, want, __LINE__);
    }
    {
        static const short want[] = {0, -1, 4239, 11288, 6137, -1, -1, 0, -1, 26950, -18665, 0, -1, -1, -1, -1, 0, 0, 23962, 4765, -1, 0, 29938, -1, -1, 0, -1, 0, -1, 0, 20350, 0};
        same(Vec<short, 32>{0, -1, 4239, 11288, 6137, -1, -1, 0, -1, 26950, -18665, 0, -1, -1, -1, -1, 0, 0, 23962, 4765, -1, 0, 29938, -1, -1, 0, -1, 0, -1, 0, 20350, 0}, want, __LINE__);
    }
    {
        static const short want[] = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
        same(Vec<short, 32>{0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0}, want, __LINE__);
    }
    {
        static const short want[] = {-4033, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
        same(Vec<short, 32>{-4033, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0}, want, __LINE__);
    }
    {
        static const short want[] = {-18199, -1, -18199, -1, -18199, -1, -18199, -1, -18199, -1, -18199, -1, -18199, -1, -18199, -1, -18199, -1, -18199, -1, -18199, -1, -18199, -1, -18199, -1, -18199, -1, -18199, -1, -18199, -1};
        same(Vec<short, 32>{-18199, -1, -18199, -1, -18199, -1, -18199, -1, -18199, -1, -18199, -1, -18199, -1, -18199, -1, -18199, -1, -18199, -1, -18199, -1, -18199, -1, -18199, -1, -18199, -1, -18199, -1, -18199, -1}, want, __LINE__);
    }
    {
        static const int want[] = {-2147483647, 1};
        same(Vec<int, 2>{-2147483647, 1}, want, __LINE__);
    }
    {
        static const int want[] = {1, 1};
        same(Vec<int, 2>{1, 1}, want, __LINE__);
    }
    {
        static const int want[] = {1, 0};
        same(Vec<int, 2>{1, 0}, want, __LINE__);
    }
    {
        static const int want[] = {-1858741875, 0};
        same(Vec<int, 2>{-1858741875, 0}, want, __LINE__);
    }
    {
        static const int want[] = {0, -2147483647, 0, 0};
        same(Vec<int, 4>{0, -2147483647, 0, 0}, want, __LINE__);
    }
    {
        static const int want[] = {305386487, 305386487, 305386487, 305386487};
        same(Vec<int, 4>{305386487, 305386487, 305386487, 305386487}, want, __LINE__);
    }
    {
        static const int want[] = {-2147483647, 0, 0, 0};
        same(Vec<int, 4>{-2147483647, 0, 0, 0}, want, __LINE__);
    }
    {
        static const int want[] = {1625460943, 0, 1625460943, 0};
        same(Vec<int, 4>{1625460943, 0, 1625460943, 0}, want, __LINE__);
    }
    {
        static const int want[] = {0, -796417409, -2147483647, -1, 0, -1, -1498474558, 564126491};
        same(Vec<int, 8>{0, -796417409, -2147483647, -1, 0, -1, -1498474558, 564126491}, want, __LINE__);
    }
    {
        static const int want[] = {-900927137, -900927137, -900927137, -900927137, -900927137, -900927137, -900927137, -900927137};
        same(Vec<int, 8>{-900927137, -900927137, -900927137, -900927137, -900927137, -900927137, -900927137, -900927137}, want, __LINE__);
    }
    {
        static const int want[] = {214248583, 0, 0, 0, 0, 0, 0, 0};
        same(Vec<int, 8>{214248583, 0, 0, 0, 0, 0, 0, 0}, want, __LINE__);
    }
    {
        static const int want[] = {-1, -1876101248, -1, -1876101248, -1, -1876101248, -1, -1876101248};
        same(Vec<int, 8>{-1, -1876101248, -1, -1876101248, -1, -1876101248, -1, -1876101248}, want, __LINE__);
    }
    {
        static const int want[] = {-1, -1, 1, 1, -1, -2147483647, 1, 0, -1, -1781366225, 0, 0, 27775733, 1, -2147483647, -1};
        same(Vec<int, 16>{-1, -1, 1, 1, -1, -2147483647, 1, 0, -1, -1781366225, 0, 0, 27775733, 1, -2147483647, -1}, want, __LINE__);
    }
    {
        static const int want[] = {-1685457499, -1685457499, -1685457499, -1685457499, -1685457499, -1685457499, -1685457499, -1685457499, -1685457499, -1685457499, -1685457499, -1685457499, -1685457499, -1685457499, -1685457499, -1685457499};
        same(Vec<int, 16>{-1685457499, -1685457499, -1685457499, -1685457499, -1685457499, -1685457499, -1685457499, -1685457499, -1685457499, -1685457499, -1685457499, -1685457499, -1685457499, -1685457499, -1685457499, -1685457499}, want, __LINE__);
    }
    {
        static const int want[] = {-2020949706, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
        same(Vec<int, 16>{-2020949706, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0}, want, __LINE__);
    }
    {
        static const int want[] = {-2147483647, 1, -2147483647, 1, -2147483647, 1, -2147483647, 1, -2147483647, 1, -2147483647, 1, -2147483647, 1, -2147483647, 1};
        same(Vec<int, 16>{-2147483647, 1, -2147483647, 1, -2147483647, 1, -2147483647, 1, -2147483647, 1, -2147483647, 1, -2147483647, 1, -2147483647, 1}, want, __LINE__);
    }
    {
        static const long long want[] = {-496438305506835980};
        same(Vec<long long, 1>{-496438305506835980}, want, __LINE__);
    }
    {
        static const long long want[] = {-3066270855417346585};
        same(Vec<long long, 1>{-3066270855417346585}, want, __LINE__);
    }
    {
        static const long long want[] = {-2033472700837204946};
        same(Vec<long long, 1>{-2033472700837204946}, want, __LINE__);
    }
    {
        static const long long want[] = {-1, -1};
        same(Vec<long long, 2>{-1, -1}, want, __LINE__);
    }
    {
        static const long long want[] = {0, 0};
        same(Vec<long long, 2>{0, 0}, want, __LINE__);
    }
    {
        static const long long want[] = {-1, 0};
        same(Vec<long long, 2>{-1, 0}, want, __LINE__);
    }
    {
        static const long long want[] = {-3941136038118142474, 0};
        same(Vec<long long, 2>{-3941136038118142474, 0}, want, __LINE__);
    }
    {
        static const long long want[] = {0, 0, -1, -1};
        same(Vec<long long, 4>{0, 0, -1, -1}, want, __LINE__);
    }
    {
        static const long long want[] = {932419723895645571, 932419723895645571, 932419723895645571, 932419723895645571};
        same(Vec<long long, 4>{932419723895645571, 932419723895645571, 932419723895645571, 932419723895645571}, want, __LINE__);
    }
    {
        static const long long want[] = {-1, 0, 0, 0};
        same(Vec<long long, 4>{-1, 0, 0, 0}, want, __LINE__);
    }
    {
        static const long long want[] = {0, -1758467963594419513, 0, -1758467963594419513};
        same(Vec<long long, 4>{0, -1758467963594419513, 0, -1758467963594419513}, want, __LINE__);
    }
    {
        static const long long want[] = {-1, -1, -1, -1, 0, -1, 0, -1};
        same(Vec<long long, 8>{-1, -1, -1, -1, 0, -1, 0, -1}, want, __LINE__);
    }
    {
        static const long long want[] = {0, 0, 0, 0, 0, 0, 0, 0};
        same(Vec<long long, 8>{0, 0, 0, 0, 0, 0, 0, 0}, want, __LINE__);
    }
    {
        static const long long want[] = {-1, 0, 0, 0, 0, 0, 0, 0};
        same(Vec<long long, 8>{-1, 0, 0, 0, 0, 0, 0, 0}, want, __LINE__);
    }
    {
        static const long long want[] = {0, 0, 0, 0, 0, 0, 0, 0};
        same(Vec<long long, 8>{0, 0, 0, 0, 0, 0, 0, 0}, want, __LINE__);
    }
    {
        static const float want[] = {-0.5f, -0.5f};
        same(Vec<float, 2>{-0.5f, -0.5f}, want, __LINE__);
    }
    {
        static const float want[] = {0.0f, 0.0f};
        same(Vec<float, 2>{0.0f, 0.0f}, want, __LINE__);
    }
    {
        static const float want[] = {323.25f, 0};
        same(Vec<float, 2>{323.25f, 0}, want, __LINE__);
    }
    {
        static const float want[] = {1.0f, -987.25f};
        same(Vec<float, 2>{1.0f, -987.25f}, want, __LINE__);
    }
    {
        static const float want[] = {-875.25f, 596.25f, 0.0f, 1.0f};
        same(Vec<float, 4>{-875.25f, 596.25f, 0.0f, 1.0f}, want, __LINE__);
    }
    {
        static const float want[] = {0.0f, 0.0f, 0.0f, 0.0f};
        same(Vec<float, 4>{0.0f, 0.0f, 0.0f, 0.0f}, want, __LINE__);
    }
    {
        static const float want[] = {0.0f, 0, 0, 0};
        same(Vec<float, 4>{0.0f, 0, 0, 0}, want, __LINE__);
    }
    {
        static const float want[] = {-514.25f, -811.25f, -514.25f, -811.25f};
        same(Vec<float, 4>{-514.25f, -811.25f, -514.25f, -811.25f}, want, __LINE__);
    }
    {
        static const float want[] = {-0.5f, 0.0f, 19.25f, 0.0f, 1.0f, 707.25f, 1.0f, 0.0f};
        same(Vec<float, 8>{-0.5f, 0.0f, 19.25f, 0.0f, 1.0f, 707.25f, 1.0f, 0.0f}, want, __LINE__);
    }
    {
        static const float want[] = {0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f};
        same(Vec<float, 8>{0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f}, want, __LINE__);
    }
    {
        static const float want[] = {-0.5f, 0, 0, 0, 0, 0, 0, 0};
        same(Vec<float, 8>{-0.5f, 0, 0, 0, 0, 0, 0, 0}, want, __LINE__);
    }
    {
        static const float want[] = {-632.25f, -0.5f, -632.25f, -0.5f, -632.25f, -0.5f, -632.25f, -0.5f};
        same(Vec<float, 8>{-632.25f, -0.5f, -632.25f, -0.5f, -632.25f, -0.5f, -632.25f, -0.5f}, want, __LINE__);
    }
    {
        static const float want[] = {1.0f, 0.0f, -0.5f, 0.0f, -0.5f, 0.0f, 1.0f, -3.25f, 171.25f, -0.5f, 0.0f, 1.0f, 411.25f, -0.5f, 0.0f, 1.0f};
        same(Vec<float, 16>{1.0f, 0.0f, -0.5f, 0.0f, -0.5f, 0.0f, 1.0f, -3.25f, 171.25f, -0.5f, 0.0f, 1.0f, 411.25f, -0.5f, 0.0f, 1.0f}, want, __LINE__);
    }
    {
        static const float want[] = {0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f};
        same(Vec<float, 16>{0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f}, want, __LINE__);
    }
    {
        static const float want[] = {1.0f, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
        same(Vec<float, 16>{1.0f, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0}, want, __LINE__);
    }
    {
        static const float want[] = {679.25f, -0.5f, 679.25f, -0.5f, 679.25f, -0.5f, 679.25f, -0.5f, 679.25f, -0.5f, 679.25f, -0.5f, 679.25f, -0.5f, 679.25f, -0.5f};
        same(Vec<float, 16>{679.25f, -0.5f, 679.25f, -0.5f, 679.25f, -0.5f, 679.25f, -0.5f, 679.25f, -0.5f, 679.25f, -0.5f, 679.25f, -0.5f, 679.25f, -0.5f}, want, __LINE__);
    }
    {
        static const double want[] = {-2126.125};
        same(Vec<double, 1>{-2126.125}, want, __LINE__);
    }
    {
        static const double want[] = {1.0};
        same(Vec<double, 1>{1.0}, want, __LINE__);
    }
    {
        static const double want[] = {-4011.125};
        same(Vec<double, 1>{-4011.125}, want, __LINE__);
    }
    {
        static const double want[] = {1.0, -9453.125};
        same(Vec<double, 2>{1.0, -9453.125}, want, __LINE__);
    }
    {
        static const double want[] = {1.0, 1.0};
        same(Vec<double, 2>{1.0, 1.0}, want, __LINE__);
    }
    {
        static const double want[] = {1.0, 0};
        same(Vec<double, 2>{1.0, 0}, want, __LINE__);
    }
    {
        static const double want[] = {0.0, 1.0};
        same(Vec<double, 2>{0.0, 1.0}, want, __LINE__);
    }
    {
        static const double want[] = {0.0, 1.0, 1.0, 0.0};
        same(Vec<double, 4>{0.0, 1.0, 1.0, 0.0}, want, __LINE__);
    }
    {
        static const double want[] = {-4684.125, -4684.125, -4684.125, -4684.125};
        same(Vec<double, 4>{-4684.125, -4684.125, -4684.125, -4684.125}, want, __LINE__);
    }
    {
        static const double want[] = {-2155.125, 0, 0, 0};
        same(Vec<double, 4>{-2155.125, 0, 0, 0}, want, __LINE__);
    }
    {
        static const double want[] = {1.0, -2350.125, 1.0, -2350.125};
        same(Vec<double, 4>{1.0, -2350.125, 1.0, -2350.125}, want, __LINE__);
    }
    {
        static const double want[] = {-306.125, -773.125, 1.0, 1.0, 0.0, 0.0, 0.0, 1.0};
        same(Vec<double, 8>{-306.125, -773.125, 1.0, 1.0, 0.0, 0.0, 0.0, 1.0}, want, __LINE__);
    }
    {
        static const double want[] = {-8154.125, -8154.125, -8154.125, -8154.125, -8154.125, -8154.125, -8154.125, -8154.125};
        same(Vec<double, 8>{-8154.125, -8154.125, -8154.125, -8154.125, -8154.125, -8154.125, -8154.125, -8154.125}, want, __LINE__);
    }
    {
        static const double want[] = {1.0, 0, 0, 0, 0, 0, 0, 0};
        same(Vec<double, 8>{1.0, 0, 0, 0, 0, 0, 0, 0}, want, __LINE__);
    }
    {
        static const double want[] = {0.0, -8886.125, 0.0, -8886.125, 0.0, -8886.125, 0.0, -8886.125};
        same(Vec<double, 8>{0.0, -8886.125, 0.0, -8886.125, 0.0, -8886.125, 0.0, -8886.125}, want, __LINE__);
    }
    volatile int zero = 0;
    using Hundred = Up<100>::type;
    if (many(Hundred{}) != many_alone(&zero, Hundred{}))
        bad++, printf("many\n");
    int want[4] = {0, 0, 0, 0};
    const int step[4] = {1, -2, 3, -4};
    for (int i = 0; i < 9; i++)
        for (int k = 0; k < 4; k++) {
            int s = step[k];
            if (k == (i & 3))
                s = i;
            want[k] = (want[k] + s) ^ (5 + k);
        }
    same(looped(9), want, __LINE__);
    printf("%d bad\n", bad);
    return bad != 0;
}

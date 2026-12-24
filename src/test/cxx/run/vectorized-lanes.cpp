// The loop vectorizer's shifts by a constant, masked and sign-extended lanes, counted
// comparisons, conversions to int, and the smaller or larger of two floats: each against the
// same work done one element at a time through volatile.
extern "C" int printf(const char *, ...);

enum { N = 67 };
static unsigned words[N], made[N];
static int whole[N];
static float reals[N];

__attribute__((noinline)) static void mix(unsigned *__restrict d, const unsigned *s, int n)
{
    for (int i = 0; i < n; i++)
        d[i] = ((s[i] >> 8) & 0xff00ff) * (unsigned char)i ^ (s[i] << 5) ^
               (unsigned)((int)s[i] >> 31) ^ (unsigned)(signed char)s[i] ^
               (unsigned)(short)s[i];
}

__attribute__((noinline)) static int count_less(const float *a, float limit, int n)
{
    int c = 0;
    for (int i = 0; i < n; i++)
        c += a[i] < limit;
    return c;
}

__attribute__((noinline)) static int count_down(const int *a, int limit, int n)
{
    int c = 1000;
    for (int i = 0; i < n; i++)
        c -= a[i] > limit;
    return c;
}

__attribute__((noinline)) static int count_numbers(const float *a, int n)
{
    int c = 0;
    for (int i = 0; i < n; i++)
        c += a[i] == a[i];
    return c;
}

__attribute__((noinline)) static void convert(int *__restrict d, const float *a, int n)
{
    for (int i = 0; i < n; i++) {
        float x = a[i] * 65536.0f;
        x = x < 2147483520.0f ? x : 2147483520.0f;
        x = x > -2147483520.0f ? x : -2147483520.0f;
        d[i] = (int)x;
    }
}

/* which of two equal zeros, and what a NaN gives, are part of the result */
__attribute__((noinline)) static void smaller(float *__restrict d, const float *a, const float *b,
                                              int n)
{
    for (int i = 0; i < n; i++)
        d[i] = a[i] < b[i] ? a[i] : b[i];
}

__attribute__((noinline)) static void larger(float *__restrict d, const float *a, const float *b,
                                             int n)
{
    for (int i = 0; i < n; i++)
        d[i] = a[i] < b[i] ? b[i] : a[i];
}

static unsigned bits(float x)
{
    unsigned u;
    __builtin_memcpy(&u, &x, 4);
    return u;
}

int main()
{
    static float other[N], low[N], high[N];
    unsigned seed = 12345, wrong = 0;
    for (int i = 0; i < N; i++) {
        seed = seed * 1103515245u + 12345u;
        words[i] = seed ^ seed >> 15;
        whole[i] = (int)words[i];
        reals[i] = (float)(int)(words[i] >> 4) / 4096.0f - 20000.0f;
        other[i] = (float)(int)(words[i] >> 9) / 128.0f - 30000.0f;
    }
    reals[3] = 0.0f, other[3] = -0.0f;
    reals[4] = -0.0f, other[4] = 0.0f;
    reals[9] = __builtin_nanf(""), reals[21] = 1e30f, reals[22] = -1e30f;
    other[10] = __builtin_nanf("");
    mix(made, words, N);
    for (int i = 0; i < N; i++) {
        volatile unsigned s = words[i];
        unsigned want = ((s >> 8) & 0xff00ff) * (unsigned char)i ^ (s << 5) ^
                        (unsigned)((int)s >> 31) ^ (unsigned)(signed char)s ^ (unsigned)(short)s;
        wrong += made[i] != want;
    }
    printf("mix %u\n", wrong);
    int less = 0, more = 1000, numbers = 0;
    for (int i = 0; i < N; i++) {
        volatile float x = reals[i];
        volatile int y = whole[i];
        if (x < 100.0f)
            less++;
        if (y > -7)
            more--;
        if (x == x)
            numbers++;
    }
    printf("less %d\n", count_less(reals, 100.0f, N) - less);
    printf("down %d\n", count_down(whole, -7, N) - more);
    printf("numbers %d of %d\n", count_numbers(reals, N), numbers);
    smaller(low, reals, other, N);
    larger(high, reals, other, N);
    for (int i = 0; i < N; i++) {
        volatile float x = reals[i], y = other[i];
        float a = y, b = x;
        if (x < y)
            a = x, b = y;
        wrong += (bits(low[i]) != bits(a)) + (bits(high[i]) != bits(b));
    }
    printf("extremes %u\n", wrong);
    reals[9] = 0.75f; /* (a NaN has no int) */
    convert(whole, reals, N);
    for (int i = 0; i < N; i++) {
        volatile float x = reals[i] * 65536.0f;
        if (!(x < 2147483520.0f))
            x = 2147483520.0f;
        if (!(x > -2147483520.0f))
            x = -2147483520.0f;
        wrong += whole[i] != (int)x;
    }
    printf("convert %u %d %d\n", wrong, whole[21], whole[22]);
}

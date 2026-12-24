// What a loop computes from values it does not change is computed once in front of it: where a
// round may not reach it, or no round runs, it must neither trap nor be taken as undefined; and
// the vectors that a fill of each width stores every round.
extern "C" int printf(const char *, ...);

__attribute__((noinline)) static int guarded_division(const int *a, int x, int y, int n)
{
    int s = 0;
    for (int i = 0; i < n; i++)
        if (y != 0 && a[i] > 2)
            s += a[i] * (x / y);
    return s;
}

// x * y overflows only where no round computes it, and x * y > x is not taken as given
__attribute__((noinline)) static long long guarded_overflow(const int *a, int x, int y, int n)
{
    long long s = 0;
    for (int i = 0; i < n; i++) {
        s += a[i];
        if (a[i] > 1000)
            s += (long long)(x * y) + (x * y > x);
    }
    return s;
}

__attribute__((noinline)) static float scaled(float *d, const float *s, float x, float y, int n)
{
    float last = 0;
    for (int i = 0; i < n; i++) {
        last = s[i] * (x / y) + __builtin_sqrtf(y);
        d[i] = last;
    }
    return last;
}

static int calls;
__attribute__((noinline)) static void note(long long v) { calls += v & 7; }

__attribute__((noinline)) static long long nested_with_calls(long long x, long long y, int n)
{
    long long s = 0;
    for (int i = 0; i < n; i++)
        for (int j = 0; j < n; j++) {
            note(x * y + i);
            s += (x ^ y) * (i + 3) + j;
        }
    return s;
}

// more values than registers
__attribute__((noinline)) static unsigned long long crowded(unsigned long long x, unsigned long long y, int n)
{
    unsigned long long s = 1;
    for (int i = 0; i < n; i++) {
        s = s * (x + 1000) ^ (y * 7);
        s = s * (x + 2000) ^ (y * 11);
        s = s * (x + 3000) ^ (y * 13);
        s = s * (x + 4000) ^ (y * 17);
        s = s * (x + 5000) ^ (y * 19);
        s = s * (x + 6000) ^ (y * 23);
        s = s * (x * y + 1) ^ (x >> 5);
        s += (unsigned long long)i;
    }
    return s;
}

template <class T, int N> struct Lanes {
    Lanes<T, N / 2> low, high;
    explicit Lanes(T v) : low(v), high(v) {}
    void store(void *p) const { __builtin_memcpy(p, this, sizeof *this); }
};
template <class T> struct Lanes<T, 1> {
    T value;
    explicit Lanes(T v) : value(v) {}
};

template <class T> __attribute__((noinline)) static void fill(T *to, T value, int count)
{
    constexpr int step = 32 / sizeof(T);
    const Lanes<T, step> lanes(value);
    while (count >= step) {
        lanes.store(to);
        to += step;
        count -= step;
    }
    while (count-- > 0)
        *to++ = value;
}

template <class T> static int filled(T value)
{
    T room[75];
    int wrong = 0;
    for (int count = 0; count < 73; count++) {
        for (T &t : room)
            t = T(1);
        fill(room + 1, value, count);
        for (int i = 0; i < 75; i++) {
            T want = T(1);
            if (i >= 1 && i <= count)
                want = value;
            wrong += room[i] != want;
        }
    }
    return wrong;
}

int main()
{
    const int a[6] = {1, 2, 3, 4, 5, 6};
    const float f[5] = {1, 2, 3, 4, 5};
    float d[5] = {};

    printf("%d %d %d\n", guarded_division(a, 7, 2, 6), guarded_division(a, 7, 0, 6),
           guarded_division(a, -2147483647 - 1, -1, 2));
    printf("%lld %lld\n", guarded_overflow(a, 2147483647, 2147483647, 6),
           guarded_overflow(a, 3, 4, 0));
    printf("%g %g\n", (double)scaled(d, f, 3, 4, 5), (double)d[0]);
    printf("%g\n", (double)scaled(d, f, 1, 0, 0));
    printf("%lld %d\n", nested_with_calls(5, 9, 4), calls);
    printf("%llu\n", crowded(123456789, 987654321, 9));
    printf("%d %d %d %d %d\n", filled<unsigned long long>(0x123456789abcdef0),
           filled<unsigned>(0x12345678), filled<unsigned short>(0x1234), filled<double>(2.5),
           filled<float>(-0.5f));
    return 0;
}

// Sums of neighbours in memory (load-sums), each held against the same sum of volatile memory: every
// count from 1 to 20, at an odd multiple of 4 bytes too, with values that wrap.
template <int Count, typename T>
struct Sum {
    static inline T of(const T *p)
    {
        return Sum<Count - 1, T>::of(p) + p[Count - 1];
    }
};

template <typename T>
struct Sum<0, T> {
    static inline T of(const T *)
    {
        return 0;
    }
};

// `carried` is what a loop keeps, `scaled` has the sum in the middle of an expression
template <int Count, typename T>
__attribute__((noinline)) T carried(const T *p, int rounds)
{
    T result = 1;
    for (int i = 0; i < rounds; i++)
        result += Sum<Count, T>::of(p + i * Count) * 5 + 3;
    return result;
}

template <int Count, typename T>
__attribute__((noinline)) T scaled(const T *p, T x)
{
    return x * 3 - (Sum<Count, T>::of(p) + x);
}

// the first element is written in front of the sum, and one in the middle of it
template <typename T>
__attribute__((noinline)) T written(T *p, T *q)
{
    p[0] = 9;
    T sum = p[0] + p[1] + p[2] + p[3];
    q[5] = 11;
    return sum + p[4] + p[5] + p[6] + p[7];
}

template <int Count, typename T>
bool check(T *p)
{
    const volatile T *slow = p;
    T expected = 1, once = 0;
    for (int i = 0; i < 3 * Count; i++)
        expected += slow[i] * 5;
    expected += 9;
    for (int i = 0; i < Count; i++)
        once += slow[i];
    if (carried<Count, T>(p, 3) != expected)
        return false;
    if (scaled<Count, T>(p, 7) != static_cast<T>(21 - (once + 7)))
        return false;
    if constexpr (Count > 1)
        return check<Count - 1, T>(p);
    return true;
}

template <typename T>
int run()
{
    alignas(16) static T values[72];
    T x = 12345;
    for (T &v : values)
        v = x = x * 1103515245u + 12345u;
    if (!check<20, T>(values))
        return 1;
    if (!check<20, T>(values + 1))
        return 2;
    T sum = 9;
    for (int i = 1; i < 8; i++)
        sum += i == 5 ? T{11} : values[i];
    return written<T>(values, values) == sum ? 0 : 3;
}

int main()
{
    if (int failed = run<unsigned>())
        return failed;
    if (int failed = run<unsigned long>())
        return 10 + failed;
    return 0;
}

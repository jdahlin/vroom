/* the order of two numbers written in each way, and compares made again with their operands
   exchanged, at the ends of every type */
template <typename T>
[[gnu::noinline]] int first(T x, T y)
{
    return x < y ? -1 : (x > y);
}
template <typename T>
[[gnu::noinline]] int second(T x, T y)
{
    return x > y ? 1 : x < y ? -1 : 0;
}
template <typename T>
[[gnu::noinline]] int third(T x, T y)
{
    return y > x ? -1 : (y < x ? 1 : 0);
}
template <typename T>
[[gnu::noinline]] int not_an_order(T x, T y)
{
    return x <= y ? -1 : (x >= y);
}
template <typename T>
[[gnu::noinline]] int overlap(T x, T y)
{
    return x < y ? -1 : (x != y);
}
template <typename T>
[[gnu::noinline]] int again(T x, T y)
{
    return (x < y) + 2 * (y < x) + 4 * (x <= y) + 8 * (y <= x) + 16 * (x == y);
}
[[gnu::noinline]] int mixed(int x, int y)
{
    return x < y ? -1 : (static_cast<unsigned>(x) > static_cast<unsigned>(y));
}

template <typename T>
int check()
{
    constexpr bool is_signed = static_cast<T>(-1) < static_cast<T>(0);
    constexpr T most = static_cast<T>(
        (static_cast<unsigned __int128>(1) << (8 * sizeof(T) - is_signed)) - 1);
    constexpr T least = static_cast<T>(is_signed ? -static_cast<__int128>(most) - 1 : 0);
    const T values[] = {least, static_cast<T>(least + 1), 0, 1, 100,
                        static_cast<T>(most / 2 + 1), static_cast<T>(most - 1), most};
    int n = 0;
    for (const T &x : values)
        for (const T &y : values) {
            int want = 0, again_want = 4 + 8 + 16;
            /* (the difference in a wider type, not the compares under test) */
            const __int128 d = static_cast<__int128>(x) - y;
            if (d < 0)
                want = -1, again_want = 1 + 4;
            else if (d != 0)
                want = 1, again_want = 2 + 8;
            n += first(x, y) != want;
            n += second(x, y) != want;
            n += third(x, y) != want;
            n += not_an_order(x, y) != (want > 0 ? 1 : -1);
            n += overlap(x, y) != want;
            n += again(x, y) != again_want;
        }
    return n;
}

int main()
{
    if (check<int>() || check<unsigned>())
        return 1;
    if (check<long>() || check<unsigned long>())
        return 2;
    if (check<short>() || check<unsigned char>())
        return 3;
    if (mixed(-1, 5) != -1 || mixed(5, -1) != 0 || mixed(7, 5) != 1 ||
        mixed(-1, -2) != 1)
        return 4;
    return 0;
}

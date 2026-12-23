/* cxx-run-flags: -std=c++20 -fsema2 */
/* [ext:clang_bit_int] [temp.deduct.type]: the width of a _BitInt deduced, a
   _BitInt as a template-argument, its rank among overloads (no promotion,
   [conv.prom]) and its mangled name (DB, DU) */
typedef _BitInt(7) s7;
typedef unsigned _BitInt(7) u7;
typedef _BitInt(65) s65;
typedef unsigned _BitInt(100) u100;

template <int N> int width(_BitInt(N))
{
    return N;
}
template <int N> int width(unsigned _BitInt(N))
{
    return -N;
}
template <s7 V> struct Narrow {
    static int get()
    {
        return static_cast<int>(V);
    }
};
template <u100 V> struct Wide {
    static int get()
    {
        return static_cast<int>(V >> 90);
    }
};
template <class T> struct Width {
    static constexpr int value = 0;
};
template <int N> struct Width<_BitInt(N)> {
    static constexpr int value = N;
};
template <int N> _BitInt(N) doubled(_BitInt(N) x)
{
    return x + x;
}
template <class T> T times(T a, T b)
{
    return a * b;
}
int which(int)
{
    return 1;
}
int which(long long)
{
    return 2;
}
int which(s7)
{
    return 3;
}
int which(double)
{
    return 4;
}

int main()
{
    s7 a = -3;
    u7 u = 100;
    s65 w = -5;
    u100 v = 7;
    int n = 0;
    n += width(a) != 7 || width(u) != -7 || width(w) != 65 || width(v) != -100;
    n += Width<s7>::value != 7 || Width<s65>::value != 65;
    n += Narrow<-3>::get() != -3 || Narrow<60>::get() != 60;
    n += Wide<static_cast<u100>(1) << 95>::get() != 32;
    n += doubled(a) != -6;
    n += which(a) != 3 || which(1) != 1;
    n += times<s7>(a, a) != 9 || times(w, w) != 25;
    n += sizeof(a + u) != 1 || !__is_same(decltype(a + u), u7);
    n += !__is_same(decltype(a + 1), int) ||
         !__is_same(decltype(w + v), u100);
    return n;
}

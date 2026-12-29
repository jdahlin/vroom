//% flags -std=c++03 -Wno-c++11-extensions
/* [class.static.data]/4, [basic.def.odr]/4: a const static data member with
   an initializer in its class needs no definition where only its value is
   read, of two words, of _BitInt and of long double as of int */
struct A {
    static const __int128 minus = -5;
    static const unsigned __int128 all = ~(unsigned __int128)0;
    static const unsigned _BitInt(77) bits = 9;
    static const long double half = 0.5L;
    int own;
};
template <class T> struct Limits {
    static const T max = (T)(((unsigned __int128)1 << 127) - 1);
    static const T min = ~max;
    static const T again = min;
};

static __int128 pass(__int128 v) { return v; }

int main()
{
    A a = {1};
    __int128 i = A::minus;
    unsigned __int128 u = a.all;
    unsigned _BitInt(77) b = A::bits;
    long double h = A::half;
    if (i != -5 || u + 1 != 0 || b != 9 || h != 0.5L)
        return 1;
    if ((unsigned long)(u >> 64) != ~0ul || (long)(i >> 64) != -1)
        return 2;
    __int128 low = Limits<__int128>::again;
    if (low >= 0 || low - 1 < 0 || pass(Limits<__int128>::max) != -(low + 1))
        return 3;
    if (Limits<__int128>::min >= Limits<__int128>::max || !(A::minus < 0))
        return 4;
    return 0;
}

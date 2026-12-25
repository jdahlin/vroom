/* cxx-run-flags: -std=c++20 -fsema2 */
/* [ext:gnu_int128] constants of two words wherever the language keeps one:
   enumerations of a 128-bit underlying type, template arguments, case
   labels and constant conditions */
using i128 = __int128;
using u128 = unsigned __int128;

constexpr u128 high = (u128)1 << 70;

enum class Wide : u128 { low = 5, big = (u128)1 << 70, next, last = big + 7 };

enum class Signed : i128 { minus = -((i128)1 << 90), after };

template <i128 N> struct value {
    static constexpr i128 get = N;
};

template <u128 N> int top()
{
    return static_cast<int>(N >> 64);
}

static int pick(u128 v)
{
    switch (v) {
    case 5:
        return 1;
    case high + 5:
        return 2;
    case high + 100 ... high + 200:
        return 3;
    case ~(u128)0:
        return 4;
    default:
        return 0;
    }
}

static int sign(i128 v)
{
    switch (v) {
    case -1:
        return 1;
    case -((i128)1 << 80) ... -((i128)1 << 79):
        return 2;
    case (i128)1 << 80:
        return 3;
    default:
        return 0;
    }
}

int main()
{
    if (static_cast<u128>(Wide::next) != high + 1)
        return 1;
    if (static_cast<u128>(Wide::last) >> 64 != 64 ||
        static_cast<int>(Wide::last) != 7)
        return 2;
    static_assert(Signed::after == Signed(-((i128)1 << 90) + 1));
    if (static_cast<i128>(Signed::after) != -((i128)1 << 90) + 1)
        return 3;
    if (value<-((i128)1 << 100)>::get + ((i128)1 << 100) != 0)
        return 4;
    if (top<high * 3>() != 192)
        return 5;
    volatile u128 v = 5;
    if (pick(v) != 1 || pick(high + 5) != 2 || pick(high + 150) != 3 ||
        pick(~(u128)0) != 4 || pick(high) != 0 || pick(100) != 0)
        return 6;
    volatile i128 s = -1;
    if (sign(s) != 1 || sign(-((i128)1 << 79) - 1) != 2 ||
        sign((i128)1 << 80) != 3 || sign(0) != 0)
        return 7;
    if (high + 5 == 5)
        return 8;
    switch (high + 5) {
    case 5:
        return 9;
    default:
        break;
    }
    return 0;
}

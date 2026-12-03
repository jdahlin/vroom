// [class.compare.default]/5: a defaulted operator<=> declares a defaulted
// operator== with its class.  A CRTP base's member bodies wait for the end of
// the translation unit (the derived class is incomplete when the base is
// instantiated); the implicit == was declared only with the body, so a
// comparison before then did not see it.  V8's TimeTicks : TimeBase<TimeTicks>,
// whose base TimeConstants has a defaulted <=> of its own, then compared through
// TimeConstants' ==: every two times were equal, and Atomics.waitAsync's
// timed-out waiters resolved "ok".
namespace std {
struct strong_ordering {
    int v;
    static const strong_ordering less, equal, equivalent, greater;
    friend constexpr bool operator<(strong_ordering a, int) { return a.v < 0; }
    friend constexpr bool operator>(strong_ordering a, int) { return a.v > 0; }
    friend constexpr bool operator!=(strong_ordering a, int) { return a.v != 0; }
};
inline constexpr strong_ordering strong_ordering::less{-1};
inline constexpr strong_ordering strong_ordering::equal{0};
inline constexpr strong_ordering strong_ordering::equivalent{0};
inline constexpr strong_ordering strong_ordering::greater{1};
}
struct constants {
    static constexpr long per_second = 1000000;
    constexpr auto operator<=>(const constants &) const = default;
};
template <class T> struct time_base : constants {
    constexpr time_base() : us(0) {}
    explicit constexpr time_base(long v) : us(v) {}
    constexpr auto operator<=>(const time_base &) const = default;
    long us;
};
struct ticks : time_base<ticks> {
    constexpr ticks() = default;
    explicit constexpr ticks(long v) : time_base(v) {}
};
template <class T> struct counted {
    long v;
    constexpr auto operator<=>(const counted &) const = default;
};
struct item : counted<item> {};
static bool timed_out(const ticks &t) { return t != ticks(); }
int main()
{
    ticks a(1501007759993), b;
    if (!timed_out(a) || timed_out(b) || a == b || !(a > b))
        return 1;
    item x, y;
    x.v = 1;
    y.v = 2;
    return x == y || !(x != y) || !(x < y);
}

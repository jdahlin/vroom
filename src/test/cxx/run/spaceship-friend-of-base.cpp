// [temp.friend]/1, [dcl.spec.auto]/12: a defaulted friend <=> that a base
// class's specialization defines has its deduced type where it is used
// (WebKit's WallTime : GenericTimeMixin<WallTime>).
// std: c++20
namespace std {
struct strong_ordering {
    signed char v;
    static const strong_ordering less, equal, equivalent, greater;
    friend constexpr bool operator==(strong_ordering a, int) { return a.v == 0; }
    friend constexpr bool operator<(strong_ordering a, int) { return a.v < 0; }
    friend constexpr bool operator>(strong_ordering a, int) { return a.v > 0; }
    friend constexpr bool operator<=(strong_ordering a, int) { return a.v <= 0; }
    friend constexpr bool operator>=(strong_ordering a, int) { return a.v >= 0; }
};
inline constexpr strong_ordering strong_ordering::less{-1}, strong_ordering::equal{0}, strong_ordering::equivalent{0},
    strong_ordering::greater{1};
}

template <class D> class time_base {
public:
    static constexpr D raw(int v) { return D(v); }
    friend constexpr auto operator<=>(time_base, time_base) = default;

protected:
    constexpr explicit time_base(int v) : value(v) {}
    int value;
};

class wall : public time_base<wall> {
    friend class time_base<wall>;
    using time_base::time_base;
};

int main()
{
    wall one = wall::raw(1), two = wall::raw(2);
    if (!(one < two) || one > two || one >= two || !(one <= one))
        return 1;
    return (one <=> two).v != -1;
}

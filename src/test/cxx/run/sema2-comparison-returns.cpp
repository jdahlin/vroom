/* cxx-run-flags: -std=c++20 -fsema2 */
/* [class.spaceship]/2: a defaulted <=> of any declared return type R, its
   value static_cast<R> of the first unequal comparison; and comparisons of
   block-scope operators a template declares */
namespace std {
struct partial_ordering {
    int n;
    constexpr operator int() const { return n; }
    static const partial_ordering less, equivalent, greater, unordered;
};
constexpr partial_ordering partial_ordering::less{-1};
constexpr partial_ordering partial_ordering::equivalent{0};
constexpr partial_ordering partial_ordering::greater{1};
constexpr partial_ordering partial_ordering::unordered{2};
struct strong_ordering {
    int n;
    constexpr operator int() const { return n; }
    constexpr operator partial_ordering() const { return {n}; }
    static const strong_ordering less, equal, greater;
};
constexpr strong_ordering strong_ordering::less{-1};
constexpr strong_ordering strong_ordering::equal{0};
constexpr strong_ordering strong_ordering::greater{1};
}

struct Sign {
    int value;
    constexpr Sign(std::strong_ordering order) : value(0)
    {
        if (order < 0)
            value = -7;
        if (order > 0)
            value = 7;
    }
    constexpr bool operator==(int other) const { return value == other; }
};

struct Custom {
    int a, b;
    constexpr Sign operator<=>(const Custom &) const = default;
};

struct Weaker {
    int a;
    long b;
    std::partial_ordering operator<=>(const Weaker &) const = default;
};

struct Member {
    int n;
};

static int calls;

template <typename T> bool local(const T &x, const T &y)
{
    bool operator==(const T &, const T &);
    struct Holder {
        T held;
        bool operator==(const Holder &) const = default;
    };
    return Holder{x} == Holder{y};
}

bool operator==(const Member &x, const Member &y)
{
    calls++;
    return x.n == y.n;
}

/* (and from the body of a local class's member) */
template <typename T> bool nested(const T &x, const T &y)
{
    bool operator==(const T &, const T &);
    struct Holder {
        T held;
        bool same(const T &other) const { return held == other; }
    };
    return Holder{x}.same(y);
}

template <typename T> struct Later {
    T value;
    bool operator==(const Later &) const;
};
template <typename T>
bool Later<T>::operator==(const Later &) const = default;

int main()
{
    static_assert((Custom{1, 2} <=> Custom{1, 3}).value == -7);
    if ((Custom{2, 0} <=> Custom{1, 3}).value != 7)
        return 1;
    if ((Custom{2, 3} <=> Custom{2, 3}).value != 0)
        return 2;
    if (!(Weaker{1, 2} < Weaker{1, 3}) || Weaker{1, 2} != Weaker{1, 2})
        return 3;
    if (!local(Member{4}, Member{4}) || local(Member{4}, Member{5}))
        return 4;
    if (!nested(Member{4}, Member{4}) || nested(Member{4}, Member{5}))
        return 7;
    if (calls != 4)
        return 5;
    if (!(Later<int>{3} == Later<int>{3}) || Later<int>{3} == Later<int>{4})
        return 6;
    return 0;
}

/* cxx-run-flags: -std=c++20 -fsema2 -fno-rtti */
/* [class.compare.default]/6: arrays of any size, a virtual <=> and the
   == declared with it (/5); each comparison stops at the first difference */
/* ([cmp.categories], the part used here) */
namespace std {
struct partial_ordering { signed char v; static const partial_ordering less, equivalent, greater, unordered; friend constexpr bool operator==(partial_ordering a, int){return a.v==0;} friend constexpr bool operator<(partial_ordering a,int){return a.v==-1;} friend constexpr bool operator>(partial_ordering a,int){return a.v==1;} friend constexpr bool operator<=(partial_ordering a,int){return a.v<=0;} friend constexpr bool operator>=(partial_ordering a,int){return a.v==0||a.v==1;} friend constexpr bool operator==(partial_ordering,partial_ordering)=default;};
inline constexpr partial_ordering partial_ordering::less{-1}, partial_ordering::equivalent{0}, partial_ordering::greater{1}, partial_ordering::unordered{2};
struct weak_ordering { signed char v; static const weak_ordering less, equivalent, greater; constexpr operator partial_ordering() const { return {v}; } friend constexpr bool operator==(weak_ordering a, int){return a.v==0;} friend constexpr bool operator<(weak_ordering a,int){return a.v<0;} friend constexpr bool operator>(weak_ordering a,int){return a.v>0;} friend constexpr bool operator<=(weak_ordering a,int){return a.v<=0;} friend constexpr bool operator>=(weak_ordering a,int){return a.v>=0;} };
inline constexpr weak_ordering weak_ordering::less{-1}, weak_ordering::equivalent{0}, weak_ordering::greater{1};
struct strong_ordering { signed char v; static const strong_ordering less, equal, equivalent, greater; constexpr operator partial_ordering() const { return {v}; } constexpr operator weak_ordering() const { return {v}; } friend constexpr bool operator==(strong_ordering a, int){return a.v==0;} friend constexpr bool operator<(strong_ordering a,int){return a.v<0;} friend constexpr bool operator>(strong_ordering a,int){return a.v>0;} friend constexpr bool operator<=(strong_ordering a,int){return a.v<=0;} friend constexpr bool operator>=(strong_ordering a,int){return a.v>=0;} };
inline constexpr strong_ordering strong_ordering::less{-1}, strong_ordering::equal{0}, strong_ordering::equivalent{0}, strong_ordering::greater{1};
}
extern "C" int printf(const char *, ...);

int compared;
struct Counted {
    int value;
    bool operator==(const Counted &other) const
    {
        compared++;
        return value == other.value;
    }
    auto operator<=>(const Counted &other) const
    {
        compared++;
        return value <=> other.value;
    }
};

struct Large {
    int first;
    Counted items[100];
    short grid[3][40];
    int last;
    bool operator==(const Large &) const = default;
    auto operator<=>(const Large &) const = default;
};

struct Ordered {
    int key;
    Ordered(int k) : key(k) {}
    virtual std::strong_ordering operator<=>(const Ordered &) const = default;
};
struct Reversed : Ordered {
    Reversed(int k) : Ordered(k) {}
    std::strong_ordering operator<=>(const Ordered &other) const noexcept override
    {
        return other.key <=> key;
    }
    bool operator==(const Ordered &other) const noexcept override
    {
        return key + 1 == other.key;
    }
};

struct Bytes {
    unsigned char b[70];
    bool operator==(const Bytes &) const = default;
    auto operator<=>(const Bytes &) const = default;
};
constexpr Bytes made(int at, unsigned char value)
{
    Bytes result{};
    result.b[at] = value;
    return result;
}
static_assert(made(69, 1) != made(69, 2));
static_assert(made(69, 2) == made(69, 2));
static_assert(made(69, 1) < made(68, 1));
static_assert(made(3, 200) > made(3, 100));

int failures;
void check(int line, bool ok)
{
    if (!ok) {
        printf("line %d\n", line);
        failures++;
    }
}
#define CHECK(e) check(__LINE__, e)

int main()
{
    static Large a, b;
    CHECK(a == b);
    CHECK(compared == 100);
    compared = 0;
    CHECK((a <=> b) == 0);
    CHECK(compared == 100);
    b.items[42].value = 7;
    compared = 0;
    CHECK(!(a == b));
    CHECK(compared == 43);
    compared = 0;
    CHECK(a < b);
    CHECK(compared == 43);
    b.first = -1;
    compared = 0;
    CHECK(a > b);
    CHECK(a != b);
    CHECK(compared == 0);
    b = a;
    b.grid[2][39] = -1;
    CHECK(b < a && b != a);
    b = a;
    b.last = 1;
    CHECK(b > a && b != a);

    Ordered two(2), three(3);
    Reversed back(2);
    const Ordered &dynamic = back;
    CHECK(two < three && two != three);
    CHECK(dynamic > three);
    CHECK(dynamic == three);
    CHECK(!(dynamic == two));
    if (failures == 0)
        printf("ok\n");
    return failures != 0;
}

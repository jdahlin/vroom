/* Attributes of structured bindings (P0609R3), _ declared again in a
   controlled statement and after an extern declaration (P2169R4), and
   typeof of a bit-field (clang's SemaCXX/unused-bindings.cpp and bitfield.cpp,
   GCC's cpp26/decomp1.C and cpp26/name-independent-decl3, 7 and 9.C). */
struct Pair {
    int first, second;
};
struct Triple {
    int a, b, c;
};
struct Bits {
    unsigned low : 3;
    int high : 5;
};

template <class A, class B> struct Same {
    static constexpr bool value = false;
};
template <class A> struct Same<A, A> {
    static constexpr bool value = true;
};

int _ = 40;

static int attributed(Pair p)
{
    auto [a [[maybe_unused]], b] = p;
    auto &[c [[maybe_unused]], d [[gnu::unused]]] = p;
    c = 7;
    return b * 10 + p.first + d;
}

template <class T> static int in_template(T t)
{
    int sum = 0;
    auto [x, y [[maybe_unused]]] = t;
    T list[2] = {t, t};
    for (auto [first [[maybe_unused]], second] : list)
        sum += second;
    return sum + x;
}

struct One {
    int only;
};
static int one(One o)
{
    auto [only [[maybe_unused]]] = o;
    return only;
}

static int bar(int n)
{
    return n;
}

static int controlled()
{
    int sum = 0;
    for (int _ = bar(3); _ < 100; _ += 50) {
        sum += _;
        int _ = 1;
        sum += _;
    }
    if (int _ = bar(5)) {
        int _ = 2;
        sum += _;
    }
    Triple list[2] = {{1, 2, 3}, {4, 5, 6}};
    for (auto [_, _, last] : list) {
        int _ = ++last;
        sum += _;
    }
    for (auto _ : list)
        sum += _.b;
    return sum;
}

static int after_extern()
{
    extern int _;
    extern int _;
    ++_;
    int before = _;
    int _ = 1;
    return before;
}

template <class T> static int typeof_member(T t)
{
    __typeof__(t.low) wide = 100;
    wide += t.low;
    return static_cast<int>(wide);
}

int main()
{
    Bits bits{5, -3};
    static_assert(Same<__typeof__(bits.low), unsigned>::value);
    static_assert(Same<__typeof__(bits.high), int>::value);
    static_assert(Same<__typeof__(+bits.low), int>::value);
    if (attributed({1, 2}) != 29)
        return 1;
    if (in_template(Pair{3, 4}) != 11)
        return 2;
    if (one({6}) != 6)
        return 3;
    /* 3 + 1 + 53 + 1, 2, 4 + 7, 2 + 5 */
    if (controlled() != 78)
        return 4;
    if (after_extern() != 41 || ::_ != 41)
        return 5;
    if (typeof_member(bits) != 105)
        return 6;
    return 0;
}

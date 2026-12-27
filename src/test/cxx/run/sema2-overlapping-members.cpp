/* cxx-run-requires: os!=windows */
/* [dcl.attr.nouniqueaddr]/2, [intro.object]/7: a potentially-overlapping
   member's tail padding, and all of an empty one, may hold another
   subobject, which its initialization and assignment leave alone: a virtual
   base class is there before the member is initialized. */
extern "C" int printf(const char *, ...);

struct Tail {
    int a;
    char b;
    constexpr Tail() : a(1), b(2)
    {
    }
    constexpr Tail(int x, char y) : a(x), b(y)
    {
    }
};
struct Base {
    char kept[3];
    Base() : kept{11, 12, 13}
    {
    }
};
bool flag = true;
Tail other(5, 6);
struct Copied : virtual Base {
    [[no_unique_address]] Tail t;
    Copied(const Tail &from) : t(from)
    {
    }
};
struct Chosen : virtual Base {
    [[no_unique_address]] Tail t;
    Chosen() : t(((void)flag, Tail(5, 6)))
    {
    }
};
struct Zeroed {
    int a;
    char b;

  private:
    char hidden;
};
struct Valued : virtual Base {
    [[no_unique_address]] Zeroed z;
    Valued() : z()
    {
    }
};
template <class T> int kept(const T &object)
{
    return object.kept[0] == 11 && object.kept[1] == 12 && object.kept[2] == 13;
}

struct Empty {};
struct Value {
    int v;
    [[no_unique_address]] Empty e;
    constexpr Value(int x) : v(x), e()
    {
    }
};
struct Pair {
    [[no_unique_address]] Tail first;
    char second;
};
constexpr Value constant(77);
constexpr Pair pair{{3, 4}, 5};
static_assert(constant.v == 77 && pair.first.b == 4 && pair.second == 5);
constexpr int assigned()
{
    Pair p{{3, 4}, 5};
    Value v(9);
    p.first = Tail(8, 9);
    v.e = Empty();
    return p.first.a * 100 + p.first.b * 10 + p.second + v.v;
}
static_assert(assigned() == 904);

/* passed and returned by the fields it has */
struct Passed {
    [[no_unique_address]] Empty e;
    double d;
    [[no_unique_address]] Empty f;
};
[[gnu::noinline]] Passed twice(Passed p)
{
    p.d *= 2;
    return p;
}

struct Holds {
    [[no_unique_address]] Empty e;
};
struct Inner : Empty {
    int i;
};
struct AtFirst : Empty {
    Holds h;
    int i;
};
static_assert(__is_empty(Holds) && !__is_empty(Value));
static_assert(!__is_standard_layout(AtFirst) && __is_standard_layout(Inner));

int main()
{
    Copied c(other);
    Chosen d;
    Valued z;
    int bad = 0;
    if (!kept(c) || c.t.a != 5 || c.t.b != 6)
        bad |= 1;
    if (!kept(d) || d.t.a != 5 || d.t.b != 6)
        bad |= 2;
    if (!kept(z) || z.z.a || z.z.b)
        bad |= 4;
    c.t = d.t = Tail(8, 9);
    if (!kept(c) || !kept(d) || c.t.b != 9)
        bad |= 8;
    Pair p{{3, 4}, 5};
    p.first = other;
    if (p.second != 5 || p.first.b != 6)
        bad |= 16;
    if (twice({{}, 1.5, {}}).d != 3)
        bad |= 32;
    if (assigned() != 904)
        bad |= 64;
    printf("%d %d %d\n", bad, static_cast<int>(sizeof(Pair)),
           static_cast<int>(sizeof(Value)));
    return bad;
}

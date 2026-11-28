/* [temp.param]/6-8: non-type template-parameters of structural class type.
   Equivalent arguments ([temp.type]/2) name one specialization and one
   template parameter object; the symbols are clang's (cxx-run compares). */

enum class Tag : unsigned short { null = 0, first = 1, last = 7, any = 100 };

template <class T> struct TagRange {
    constexpr TagRange(T a, T b) : first(a), last(b)
    {
    }
    constexpr TagRange(T t) : first(t), last(t)
    {
    }
    constexpr TagRange() : first(), last()
    {
    }
    constexpr bool Contains(T t) const
    {
        return first <= t && t <= last;
    }
    constexpr bool IsEmpty() const
    {
        return first == T() && last == T();
    }
    T first, last;
};
using Range = TagRange<Tag>;

constexpr Range everything(Tag::first, Tag::any);

template <Range r> int width()
{
    static_assert(!r.IsEmpty());
    return static_cast<int>(r.last) - static_cast<int>(r.first);
}

template <Range r> const Range *object()
{
    return &r;
}

/* the parameter forwarded, and a conversion from a dependent value */
template <Range r> int forwarded()
{
    return width<r>();
}
template <Tag t> int single()
{
    return forwarded<t>();
}

template <Range r> int counter()
{
    static int n = 0;
    return ++n;
}

struct Point {
    int x, y;
};
struct Base {
    int b;
};
struct Mixed : Base {
    Point points[3];
    bool flag;
    char name[4];
    long long wide;
};
template <Point p> int sum()
{
    return p.x * 10 + p.y;
}
template <Mixed m> int mixed()
{
    return m.b + m.points[0].x + m.points[2].y + m.flag + m.name[1] +
           static_cast<int>(m.wide);
}

struct Empty {
};
template <Empty> int empty()
{
    return 3;
}

union Number {
    int i;
    float f;
};
struct Floats {
    Number n;
    double d;
    float f;
};
template <Floats v> int floats()
{
    return static_cast<int>(v.d * 2) + static_cast<int>(v.f * 4);
}

int global = 40;
int add_two(int v)
{
    return v + 2;
}
struct Pointers {
    int *object;
    int (*function)(int);
    int Point::*member;
};
template <Pointers p> int through()
{
    Point q{1, 2};
    return p.function(*p.object) + q.*p.member;
}

template <Point p> struct Holder {
    static int get();
};
template <Point p> int Holder<p>::get()
{
    return p.x + p.y;
}
template <> struct Holder<Point{9, 9}> {
    static int get()
    {
        return -1;
    }
};

template <Point p> int deduced(Holder<p>)
{
    return p.y;
}

int main()
{
    if (width<everything>() != 99 || width<Range(Tag::first, Tag::last)>() != 6)
        return 1;
    if (width<Tag::last>() != 0 || forwarded<everything>() != 99 ||
        single<Tag::first>() != 0)
        return 2;
    if (object<everything>() != object<Range(Tag::first, Tag::any)>() ||
        object<everything>() == object<Range(Tag::first, Tag::last)>() ||
        object<everything>()->last != Tag::any)
        return 3;
    if (counter<Tag::last>() != 1 || counter<Range(Tag::last, Tag::last)>() != 2 ||
        counter<Range{}>() != 1)
        return 4;
    if (sum<Point{1, 2}>() != 12 || sum<Point{}>() != 0 ||
        sum<Point{0, 5}>() != 5 || sum<Point{-3}>() != -30)
        return 5;
    if (mixed<Mixed{{1}, {{2, 0}, {0, 0}, {0, 3}}, true, {'a', 'b'}, 5}>() !=
            1 + 2 + 3 + 1 + 'b' + 5 ||
        mixed<Mixed{}>() != 0)
        return 6;
    if (empty<Empty{}>() != 3)
        return 7;
    if (floats<Floats{{3}, 1.5, 0.5f}>() != 5 ||
        floats<Floats{{.f = 2.f}, 0.0, -0.0f}>() != 0 ||
        floats<Floats{{0}, -0.0, 0}>() != 0)
        return 8;
    if (through<Pointers{&global, add_two, &Point::y}>() != 44)
        return 9;
    if (Holder<Point{4, 5}>::get() != 9 || Holder<Point{9, 9}>::get() != -1 ||
        deduced(Holder<Point{4, 5}>()) != 5)
        return 10;
    return 0;
}

/* [diff.cpp17.dcl.dcl]/3: before C++20 a class whose constructors are all
   defaulted or deleted is an aggregate; [dcl.init]/17.6.2.2 (P0960R3): and
   T(1, 2) does not initialize one */
//% flags -std=c++17
struct Point {
    int x, y;
};
struct Deleted {
    Deleted() = delete;
    int x;
};
struct NoCopy {
    int *p;
    NoCopy(const NoCopy &) = delete;
};
struct Explicit {
    explicit Explicit() = default;
};
struct Provided {
    Provided();
    int x;
};
Provided::Provided() = default;
template <class T, class = void> struct Parenthesized {
    static constexpr bool value = false;
};
template <class T> struct Parenthesized<T, decltype(void(T(1, 2)))> {
    static constexpr bool value = true;
};
static_assert(!Parenthesized<Point>::value);
static_assert(!__is_constructible(Point, int, int));
static_assert(__is_aggregate(Deleted) && __is_aggregate(NoCopy));
static_assert(!__is_aggregate(Explicit) && !__is_aggregate(Provided));
int main()
{
    int n = 5;
    Deleted d{};
    Deleted e{2};
    NoCopy g{&n};
    return d.x + e.x + *g.p - 7;
}

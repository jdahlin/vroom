/* cxx-run-flags: -std=c++20 */
// [class.temporary]/6, [basic.start.static]/2: a temporary bound to a
// reference member of a constant-initialized aggregate is constant data too:
// constinit holds, and an earlier dynamic initializer sees the values.
struct A {
    int &&r = 7;
};
struct B {
    A x, y;
};
struct Point {
    int h, v;
};
struct C {
    const Point &p;
    const B &nested;
    const char *text;
};
extern B b;
int look();
int early = look();
constinit B b = {};
constinit A many[2] = {{1}};
constinit C c = {{3, 4}, {{5}, {}}, "abc"};
constinit const Point &whole = {8, 9};
int look() { return b.x.r * 10 + b.y.r; }
template <class T> struct S {
    static constinit inline B held = {{static_cast<int>(sizeof(T))}, {}};
};
struct Counted {
    int n;
    ~Counted() { n = 0; }
};
struct D {
    const Counted &k;
};
D d = {{6}};

int local()
{
    static constinit B kept = {{2}, {3}};
    return ++kept.x.r + kept.y.r;
}

int main()
{
    if (early != 77 || &b.x.r == &b.y.r)
        return 1;
    b.x.r = 1;
    if (b.y.r != 7 || many[0].r != 1 || many[1].r != 7)
        return 2;
    if (c.p.h != 3 || c.p.v != 4 || c.nested.x.r != 5 || c.nested.y.r != 7 ||
        c.text[2] != 'c')
        return 3;
    if (S<char>::held.x.r != 1 || S<char[3]>::held.x.r != 3 ||
        S<char>::held.y.r != 7)
        return 4;
    if (local() != 6 || local() != 7)
        return 5;
    return whole.v != 9 || d.k.n != 6;
}

/* [class.compare.default]: a defaulted comparison operator function may be
   declared with any access */
class X
{
    int a, b;
    bool operator==(const X &) const = default;

  public:
    X(int p, int q) : a(p), b(q) {}
    bool eq(const X &o) const { return *this == o; }
    bool ne(const X &o) const { return *this != o; }
};
class Y
{
  protected:
    bool operator==(const Y &) const = default;

  public:
    int v;
};
struct Z : Y {
    bool eq(const Z &o) const { return Y::operator==(o); }
};
template <class T> class P
{
    T t;
    bool operator==(const P &) const = default;

  public:
    P(T v) : t(v) {}
    bool eq(const P &o) const { return *this == o; }
};
int main()
{
    X x(1, 2), y(1, 3);
    if (!x.eq(x) || x.eq(y) || x.ne(x) || !x.ne(y))
        return 1;
    Z z, w;
    z.v = 4;
    w.v = 4;
    if (!z.eq(w))
        return 2;
    w.v = 5;
    if (z.eq(w))
        return 3;
    P<int> p(1), q(2);
    if (!p.eq(p) || p.eq(q))
        return 4;
    return 0;
}

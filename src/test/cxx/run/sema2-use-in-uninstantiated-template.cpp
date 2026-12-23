/* cxx-run-flags: -std=c++20 -fsema2 -fexceptions */
/* cxx-run-requires: os!=windows */
/* [temp.inst]/4: a definition no instantiation needs is not instantiated: a
   template's own body calls nothing, its instantiation uses what it names,
   dependent or not */
class Later;
template <class T> struct Bad {
    static_assert(sizeof(T) == 0);
};
struct Helper {
    template <class T = int> static int broken(int)
    {
        return sizeof(Bad<T>);
    }
    template <class T = int> static int member(const Later &);
    template <class T> int own(T)
    {
        Bad<T> b;
        return sizeof(b);
    }
};
template <class T = int> int never(int v)
{
    return Helper::broken(v);
}
template <class T> struct Never {
    int k(Helper h)
    {
        return h.own(1) + Helper::broken(1);
    }
};
Never<int> made;
auto generic = [](auto) { return Helper::broken(1); };

/* the uses an instantiation has, none of them dependent */
static int count;
template <class T> struct Counted {
    T v;
    explicit Counted(T v) : v(v) { count += 1; }
    Counted(const Counted &o) : v(o.v) { count += 10; }
    ~Counted() { count += 100; }
    operator int() const { return v; }
    Counted operator+(int n) const { return Counted(v + n); }
    static T twice(T t) { return t + t; }
};
template <class T> T thrice(T t) { return 3 * t; }
template <class T> T given(T t = thrice(T(2))) { return t; }
template <class T> struct Range {
    T a[2];
    T *begin() { return a; }
    T *end() { return a + 2; }
};
struct Holder {
    Counted<int> c{5};
};
template <class T> int uses()
{
    int (*pointer)(int) = thrice<int>;
    int (*address)(int) = &Counted<int>::twice;
    int (Counted<int>::*member)() const = &Counted<int>::operator int;
    Counted<int> one(1);
    Counted<int> copy = one;
    int sum = pointer(1) + address(2) + (copy.*member)() + (one + 4);
    auto *p = new Counted<int>(7);
    sum += *p;
    delete p;
    Holder h;
    sum += h.c + given<int>();
    for (int i : Range<int>{{10, 20}})
        sum += i;
    return sum + [] { return thrice(100); }();
}
/* ... as template arguments, constants, and of a base, a member and an
   exception */
template <int (*F)(int)> struct Applied {
    static int to(int n) { return F(n); }
};
template <int N> int plus(int n) { return n + N; }
template <class T> struct Shape {
    virtual ~Shape() {}
    virtual int sides() const { return 4; }
};
struct Square : Shape<int> {
};
template <class T> int more()
{
    static constexpr int (*table[])(int) = {plus<1>, &plus<2>};
    constexpr int (*one)(int) = plus<3>;
    auto &reference = plus<4>;
    int sum = Applied<plus<5>>::to(0) + table[1](0) + one(0) + reference(0);
    Square square;
    const Shape<int> &shape = square;
    sum += shape.sides();
    int (*chosen)(int) = sum ? plus<6> : plus<7>;
    try {
        throw Counted<short>(8);
    } catch (const Counted<short> &c) {
        sum += c;
    }
    if constexpr (sizeof(T) == 1)
        sum += plus<9>(0);
    else
        sum += plus<10>(0);
    return sum + chosen(0) + decltype(Counted<char>(1))(2);
}
template <class T> struct Member {
    int initialized = thrice(4L);
    static inline int shared = thrice(short(5));
};

int main()
{
    /* 3 + 4 + 1 + 5 + 7 + 5 + 6 + 30 + 300 */
    if (uses<char>() != 361)
        return 1;
    if (count != 5 * 1 + 10 + 6 * 100)
        return 2;
    /* 5 + 2 + 3 + 4 + 4 + 8 + 9 + 6 + 2 */
    if (more<char>() != 43)
        return 3;
    return Member<char>().initialized + Member<char>::shared - 27;
}

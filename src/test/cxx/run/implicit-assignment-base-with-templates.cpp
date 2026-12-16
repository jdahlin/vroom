// The implicit copy assignment of a class derived from one with a
// non-template operator= beside operator= templates calls the
// non-template ([over.match.best]/2.4), and a base whose copy assignment is
// a deleted one beside a satisfied constrained one calls the constrained
// ([over.match.best]/2.6), as std::pair under std::sub_match.
struct B {
    int v;
    B &operator=(const B &o)
    {
        v = o.v + 1;
        return *this;
    }
    template <class U> B &operator=(const U &)
    {
        v = 100;
        return *this;
    }
};
struct D1 : B {
    bool m;
};

template <class T> struct Pair {
    T first, second;
    Pair &operator=(const Pair &) = delete;
    Pair &operator=(const Pair &o)
        requires(sizeof(T) > 0)
    {
        first = o.first;
        second = o.second;
        return *this;
    }
    Pair &operator=(Pair &&o)
        requires(sizeof(T) > 0)
    {
        first = o.first;
        second = o.second;
        return *this;
    }
};
template <class T> struct D2 : Pair<T> {
    bool matched;
};

int main()
{
    D1 p{}, q{};
    q.v = 4;
    p = q;
    if (p.v != 5)
        return 1;
    D2<int> a{}, b{};
    b.first = 7;
    b.second = 9;
    a = b;
    if (a.first != 7 || a.second != 9)
        return 2;
    return 0;
}

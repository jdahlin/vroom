// [except.ctor]/3: a constructor left by an exception destroys its fully
// constructed base classes, also those with virtual bases (their base object
// destructors, with a sub-VTT) and members of such classes.
static int order = 0;

struct T {
    int n;
    T(int n) : n(n) {}
    ~T() { order = order * 10 + n; }
};

struct V {
    T x{1};
};
struct W : virtual V {
    T w{2};
};
// destroyed by W's base object destructor, in the complete object variant
struct X : W {
    X() { throw 1; }
};
// ... and from a base object constructor that itself throws
struct Y : W {
    T y{3};
    Y() { throw 1; }
};
struct Z : Y {
};
// a virtual base that has virtual bases
struct VW : virtual W {
    VW() { throw 1; }
};
// a member of a class with virtual bases
struct M {
    W w;
    M() { throw 1; }
};

template <class C> static bool destroys(int expected)
{
    order = 0;
    try {
        C c;
    } catch (int) {
        return order == expected;
    }
    return false;
}

int main()
{
    if (!destroys<X>(21))
        return 1;
    if (!destroys<Y>(321))
        return 2;
    if (!destroys<Z>(321))
        return 3;
    if (!destroys<VW>(21))
        return 4;
    if (!destroys<M>(21))
        return 5;
    return 0;
}

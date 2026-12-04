// [conv.mem]/2: a pointer to member of a base converts to a pointer to
// member of a derived class, in __is_convertible and through a pair-like
// constructor whose explicit-specifier asks it (libc++'s pair in LLVM's
// LVElement dispatch table of members its base LVObject declares); B is at
// a nonzero offset in E
struct A {
    int pad = 7;
    int geta() const { return pad; }
};
struct B {
    int v = 5;
    bool a() const { return v == 5; }
    int get() const { return v; }
};
struct E : A, B {
    int w = 9;
};
using G = bool (E::*)() const;
using H = int (E::*)() const;
static_assert(__is_convertible(bool (B::*)() const, G), "");
static_assert(!__is_convertible(G, bool (B::*)() const), "");

template <class T1, class T2> struct pair {
    T1 first;
    T2 second;
    template <class U1, class U2>
    explicit(!__is_convertible(U1, T1) || !__is_convertible(U2, T2))
        pair(U1 &&u1, U2 &&u2)
        : first(u1), second(u2)
    {
    }
};

int main()
{
    E e;
    G g = &E::a;
    if (!(e.*g)())
        return 1;
    pair<int, H> table[] = {{1, &E::get}, {2, &E::geta}};
    if ((e.*table[0].second)() != 5)
        return 2;
    if ((e.*table[1].second)() != 7)
        return 3;
    int E::*p = &E::v;
    if (e.*p != 5)
        return 4;
    return 0;
}

// [expr.eq]/4: a pointer to a virtual member function compares unequal to a
// null member pointer, which is constant; only two non-null pointers where
// one is virtual are unspecified.
struct S {
    virtual int g() const { return 1; }
    int f() const { return 2; }
};

int main()
{
    constexpr int (S::*pg)() const = &S::g;
    constexpr int (S::*pf)() const = &S::f;
    constexpr int (S::*pn)() const = nullptr;
    static_assert(pg != nullptr);
    static_assert(pg != pn);
    static_assert(!(pg == nullptr));
    static_assert(pf != pn && pn == nullptr);
    S s;
    if ((s.*pg)() != 1 || (s.*pf)() != 2)
        return 1;
    return 0;
}

// [expr.ref]/6.1: a member and a static data member whose type the
// template arguments make a reference are lvalues of what they refer to in
// the instantiated member functions.
template <class L> struct Held {
    L held;
    static L shared;
    Held(L in) : held(in) {}
    bool same(int v) const { return held == v; }
    int more() const { return this->held + shared; }
    void set(int v) { held = v; }
};
template <class L> struct Plain {
    L held;
    Plain(L in) : held(in) {}
    bool same(int v) const { return held == v; }
    void set(int v) { held = v; }
};
int common = 30;
template <class L> L Held<L>::shared = common;

int main()
{
    int k = 4;
    Held<const int &> constant(k);
    Held<int &> mutable_(k);
    Plain<int> copy(k);
    k = 5;
    if (!constant.same(5) || !mutable_.same(5) || !copy.same(4))
        return 1;
    mutable_.set(7);
    copy.set(9);
    common = 31;
    if (k != 7 || constant.more() != 38 || mutable_.more() != 38)
        return 2;
    return copy.held - 9;
}

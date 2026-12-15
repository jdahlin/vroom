/* [special]/6: a defaulted copy or move constructor with a satisfied requires-clause is the eligible one beside an
   unconstrained user-provided constructor (libstdc++'s _Optional_base); an unsatisfied one leaves the user's */
static int user_copies;
struct Plain {
    int a;
};
struct Counted {
    int a;
    Counted(int v) : a(v) {}
    Counted(const Counted &o) : a(o.a) { user_copies++; }
};
template <class T> struct Holder {
    T v;
    Holder(T x) : v(x) {}
    Holder(const Holder &o) : v(o.v) { user_copies += 100; }
    Holder(const Holder &) requires __is_trivially_copyable(T) = default;
};
int main()
{
    Holder<Plain> p(Plain{7});
    Holder<Plain> q(p);
    Holder<Counted> c(Counted(3));
    int before = user_copies;
    Holder<Counted> d(c);
    static_assert(__is_trivially_copyable(Holder<Plain>), "");
    static_assert(!__is_trivially_copyable(Holder<Counted>), "");
    if (q.v.a != 7 || d.v.a != 3)
        return 1;
    if (user_copies - before != 101)
        return 2;
    return 0;
}

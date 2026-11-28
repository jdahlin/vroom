/* [class.default.ctor]/1, [over.match.best]/2.4: a class whose only
   constructors are templates and whose member has a deleted copy
   constructor (so the implicit copy constructor is deleted and no
   constructor entity exists) is still default-initialized by the template's
   specialization, which constructs its members: libc++'s
   std::tuple<DefaultOnly>, a __tuple_leaf of a type without copies. */
struct N {
    int d;
    N() : d(-1) {}
    N(const N &) = delete;
};
struct T3 {
    N b;
    template <class X = int> T3() {}
};
struct T6 {
    N b;
    template <class X = int> T6(X = 0) {}
};
struct Outer {
    T3 t;
};
int main()
{
    T3 a;
    if (a.b.d != -1)
        return 1;
    T6 b;
    if (b.b.d != -1)
        return 2;
    Outer o;
    if (o.t.b.d != -1)
        return 3;
    return 0;
}

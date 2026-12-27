/* [dcl.meaning]/1, [temp.mem]/1: function templates of a namespace and of a
   class, a constructor template among them, and operators, defined out of it;
   [dcl.fct]/5: a parameter's top-level const is not of the type */
struct S {
    int v;
    template <class T> S(T t);
    template <class T> int get(T) const;
    template <class T> static int once(T);
    template <class T> S &add(T x);
    int operator()(int);
    S &operator=(const S &);
};
template <class T> S::S(T t) : v(t) {}
template <class T> int S::get(const T a) const { return v + a; }
template <class T> int S::once(T a) { return a; }
template <class T> S &S::add(T x)
{
    v += x;
    return *this;
}
int S::operator()(int x) { return v * x; }
S &S::operator=(const S &from)
{
    v = from.v + 1;
    return *this;
}
namespace N
{
template <class T> int f(T);
template <class T, int I = 4> int g(T);
namespace M
{
template <class T> int f(T);
}
} // namespace N
template <class T> int N::f(T a) { return a + 1; }
template <class T, int I> int N::g(T a) { return a + I; }
/* a qualified call of dependent arguments, resolved where it is made */
template <class T> int N::M::f(T a) { return N::f(a) + 1; }
/* [temp.expl.spec]/5: the members of an explicitly specialized class */
template <class T> struct Traits;
template <> struct Traits<S> {
    static int plain(int i);
    template <class T> static int made(T t);
};
int Traits<S>::plain(int i) { return i + 1; }
template <class T> int Traits<S>::made(T t) { return t + 2; }

int main(int argc, char **)
{
    S s(3L);
    if (s.get(4) != 7 || S::once(3) != 3)
        return 1;
    s.add(2);
    if (s(2) != 10)
        return 2;
    S t(argc);
    t = s;
    if (t.v != 6)
        return 3;
    if (N::f(3) != 4 || N::g(1) != 5 || N::M::f(3) != 5)
        return 4;
    if (Traits<S>::plain(1) != 2 || Traits<S>::made(1) != 3)
        return 5;
    return 0;
}

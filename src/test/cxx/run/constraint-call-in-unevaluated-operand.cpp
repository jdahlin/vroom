/* cxx-run-flags: -std=c++20 */
/* [temp.constr.atomic]/3: an atom is a constant expression whatever asked for
   its satisfaction: a call in it is evaluated also when a decltype or an
   implicit assignment operator did (libstdc++'s pair<U1, U2> member). */
template <class A> struct P {
    A a;
    template <class U> static constexpr bool ok() { return sizeof(U) > 0; }
    template <class U>
    P &operator=(const P<U> &p)
        requires(ok<U>())
    {
        a = p.a;
        return *this;
    }
};
template <class X> X &&value();
static_assert(sizeof(decltype(value<P<int> &>() = value<const P<int> &>())));

struct T {
    P<int> v;
};

int main()
{
    T t{{1}}, u{{0}};
    t = u;
    return t.v.a;
}

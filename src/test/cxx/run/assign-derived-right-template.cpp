/* [over.match.best]/2, [over.ics.rank]/4.4: x = d, d of a class derived
   from x's class X, with a member template operator=(U) that matches d exactly
   (V8's Tagged<T> = Tagged<U>): the template's identity conversion
   beats the implicit copy assignment's derived-to-base conversion. */
struct Base {
    long p = 0;
};
template <class T> struct Tg : Base {
    Tg() = default;
    template <class U>
    requires(!__is_same(U, Tg<T>))
    constexpr Tg &operator=(U o)
    {
        p = o.p + 1;
        return *this;
    }
};
struct M {};
struct D : Tg<M> {};
template <class T> struct Wrap : Tg<T> {};

int main()
{
    Tg<M> m;
    Wrap<M> w;
    w.p = 5;
    m = w;
    if (m.p != 6)
        return 1;
    return 0;
}

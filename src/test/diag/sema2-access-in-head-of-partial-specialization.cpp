/* diag-vxx-flags: -std=c++20  */
/* [temp.class.spec]/10 exempts the arguments; the template-head is checked */
class Closed
{
    static constexpr int number = 1;
    struct Inner {
    };
};
template <class T, int N> struct Primary {
};
template <class T, decltype(Closed::number) N> struct Primary<T *, N> {
};
template <int N> struct Primary<Closed::Inner, N> {
};
template <class T, class U> struct Other {
};
template <class T, class U = Closed::Inner> struct Third;
template <class T, decltype(Closed::number) N> struct Fourth;

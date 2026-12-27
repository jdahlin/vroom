/* [temp.class.order]: partial specializations for a class with a non-type parameter of type auto (QObjectCompatProperty) */
template <class...> using V = void; template <class T> T &&dv(); struct PD { int bd() const; int x; }; template <class C, class T, auto O> struct CP { int bd() const; };
template <class P, typename = void> struct I { static constexpr int v = 0; };
template <class P> struct I<const P, V<decltype(dv<P>().bd())>> { static constexpr int v = 1; };
template <class P> struct I<P, V<decltype(dv<P>().bd())>> { static constexpr int v = 2; };
template <class C, class T, auto O> struct I<CP<C, T, O>, V<C>> { static constexpr int v = 3; };
int main() { return I<PD>::v * 10 + I<const PD>::v + I<CP<PD, int, 3>>::v - 24; }

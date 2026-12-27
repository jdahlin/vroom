/* [temp.class.order], [temp.deduct.type]/18: X<T, V> with auto V against X<T, 3>, X<int, V> and X<T, V> twice */
template <class T, auto V> struct X {}; template <class T, int V> struct Y {}; template <class T, class = void> struct S { static constexpr int v = 0; };
template <class T> struct S<T *> { static constexpr int v = 1; };
template <class T, auto V> struct S<X<T, V>> { static constexpr int v = 2; };
template <class T> struct S<X<T, 3>> { static constexpr int v = 3; };
template <auto V> struct S<X<int, V>> { static constexpr int v = 4; };
template <class T, class U> struct Z { static constexpr int v = 0; }; template <class T, auto V, class U> struct Z<X<T, V>, U> { static constexpr int v = 1; }; template <class T, auto V> struct Z<X<T, V>, X<T, V>> { static constexpr int v = 2; };
int main() { return S<X<char, 1>>::v * 100 + S<X<char, 3>>::v * 10 + S<X<int, 2>>::v - 234 + Z<X<int, 1>, int>::v * 10 + Z<X<int, 1>, X<int, 1>>::v - 12; }

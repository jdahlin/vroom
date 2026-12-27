/* diag-vxx-flags: -std=c++20 */
/* [temp.inst]/3: a static data member's initializer is instantiated where the
   member is named, and an error in it is no substitution failure */
template <class T> struct X {
    static constexpr bool value = T::value;
};
X<char> unused;
template <class T, bool = X<T>::value> int f(int);
template <class T> int f(...);
int z = f<char>(1);

template <class T> concept C = X<T>::value;
static_assert(!C<int>);

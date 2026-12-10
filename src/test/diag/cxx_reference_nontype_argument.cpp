/* diag-flags: -std=c++98 */
/* A reference non-type parameter binds neither a const reference's object
   nor a value parameter. */
template <int, int &R> struct B;
template <const int &R> struct B<0, R> {};

template <int, const int &R> struct D;
template <int N> struct D<0, N> {};

/* cxx-run-flags: -fsema2 */
/* [temp.deduct]/2, [temp.expl.spec]: a member template specialized by explicit
   arguments of a pack whose types are the class template's */
template<typename ...T> struct A { template <T... V> void f(int i, int (&... arr)[V]); template <T... V> static int k(); template <class U, T... V> void m(U, int (&...arr)[V]); };
template<> template<> void A<int, int>::f<1, 1>(int i, int (&arr1a)[1], int (&arr2a)[1]) {}
template<> template<> int A<int, long>::k<1, 2>() { return 1; }
template<> template<> void A<int, int>::m<char, 1, 2>(char, int (&arr1a)[1], int (&arr2a)[2]) {}
int main() { int x[1], y[1], z[2], w[3]; A<int, int> a; a.f(1, x, y); a.f<1, 1>(1, x, y); a.m('c', x, z); return A<int, long>::k<1, 2>(); }

/* cxx-run-flags: -std=c++20 */
// [temp.deduct.call]/4.2: no conversion turns a pointer to a data member
// into a pointer to a member function, so the overload is dropped (boost
// bind(&X::m, _1)).
struct X { int m; int f(int); int g(int) const noexcept; };
template<class R, class T, class A1> int bnd(R (T::*f)(A1) , A1 a1) { return 1; }
template<class R, class T, class A1> int bnd(R (T::*f)(A1) const noexcept, A1 a1) { return 2; }
template<class A1, class M, class T> int bnd(M T::*f, A1 a1) { return 3; }
int main() { return bnd(&X::m, 1) != 3; }

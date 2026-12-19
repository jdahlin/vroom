/* cxx-run-flags: -std=c++20 */
// [temp.deduct.call]/4.2, [conv.fctptr]: a pointer to a noexcept member function
// converts to one without; a const one is another type (boost bind(&X::f0, &x)).
struct X { int f0() noexcept { return 0; } int g0() const noexcept { return 0; } int h0() { return 0; } };
template<class R, class T, class A1> int bnd(R (T::*f)(), A1 a1) { return 1; }
template<class R, class T, class A1> int bnd(R (T::*f)() const, A1 a1) { return 2; }
template<class R, class T, class A1> int bnd(R (T::*f)() noexcept, A1 a1) { return 3; }
template<class R, class T, class A1> int bnd(R (T::*f)() const noexcept, A1 a1) { return 4; }
template<class A1, class M, class T> int bnd(M T::*f, A1 a1) { return 5; }
int main() { X x; return (bnd(&X::f0, &x) != 3) + (bnd(&X::g0, &x) != 4) + (bnd(&X::h0, &x) != 1); }

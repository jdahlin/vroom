/* cxx-run-flags: -std=c++20 */
// [temp.deduct.call]/4.2: no conversion changes a function pointer's return or
// parameter types, so the overload is dropped (boost bind<void>(f_1, _1)).
long f_1(long a) { return a; }
template<class R> int bnd(R (*f)()) { return 0; }
template<class R, class B1, class A1> int bnd(R (*f)(B1), A1 a1) { return 1; }
template<class R, class B1, class B2, class A1, class A2> int bnd(R (*f)(B1, B2), A1 a1, A2 a2) { return 2; }
template<class R, class F, class... A> int bnd(F f, A... a) { return 3; }
int main() { return bnd<void>(f_1, 1) != 3; }

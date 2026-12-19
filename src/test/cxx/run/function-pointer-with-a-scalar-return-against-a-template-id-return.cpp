/* cxx-run-flags: -std=c++20 */
// [temp.deduct.call]/4.2: arg<I> (*)() takes no pointer to a function returning
// void (boost bind ref_compare).
template<int I> struct arg {};
template<class T> struct rw { T *p; };
template<class R, class F, class L> class bt;
struct X { int i; };
void f_1() {}
template<class T> bool rc(T const &a, T const &b) { return a == b; }
template<int I> bool rc(arg<I> const &, arg<I> const &) { return true; }
template<int I> bool rc(arg<I> (*)(), arg<I> (*)()) { return true; }
template<class T> bool rc(rw<T> const &a, rw<T> const &b) { return a.p == b.p; }
template<class R, class F, class L> bool rc(bt<R, F, L> const &a, bt<R, F, L> const &b) { return false; }
int main() { auto f = f_1; return rc(f, f) ? 0 : 0; }

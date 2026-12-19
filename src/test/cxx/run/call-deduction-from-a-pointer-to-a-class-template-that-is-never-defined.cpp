/* cxx-run-flags: -std=c++17 */
/* [temp.deduct.call]/4.3: a specialization of a template with no definition is incomplete for good, so it has no base classes: deduction against borrowed<T> * fails and the ellipsis overload is chosen (boost python's handle<> with null_ok<T> *) */
template <class T> struct borrowed {};
template <class T> struct null_ok;
template <class T> T *m(borrowed<T> *p, long);
template <class T> T *m(T *p, ...) { return p; }
struct X {};

null_ok<X> *pick() { return m((null_ok<X> *)0, 0); }
int main() { return pick() == 0 ? 0 : 1; }

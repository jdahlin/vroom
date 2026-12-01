// RUN: %clang_cc1 -std=c++17 -fsyntax-only %s
// [expr.delete]/10: no deallocation function can be selected.
struct placement_only {
  void operator delete(void *, int);
};
void f(placement_only *p) {
  delete p;
}
void g(int *p) {
  delete p;
}

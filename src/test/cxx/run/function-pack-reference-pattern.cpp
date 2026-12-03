#include <stdio.h>
struct S { int m(int, const long &, const char &) const { return 7; } };
int g(int, const int &, const double &) { return 5; }
template <typename... P> int f(int (*op)(int, const P &...)) { return sizeof...(P) * 10 + op(0, P{}...); }
template <typename... P> int h(int (S::*op)(int, const P &...) const) { S s; return sizeof...(P) * 10 + (s.*op)(0, P{}...); }
int g0(int) { return 1; }
int main() { printf("%d %d %d\n", f(&g), h(&S::m), f(&g0)); }

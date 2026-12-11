// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// expected-no-diagnostics
// C++03's null pointer constant is an integral constant expression of
// value zero: false is one, reading a non-const variable never is.
char g(int *);
double g(...);
int gz;
int a[sizeof(g(gz)) == sizeof(double) ? 1 : -1];
int b[sizeof(g(false)) == 1 ? 1 : -1];
int c[sizeof(g(1 - 1)) == 1 ? 1 : -1];
struct N { N(int); N(void *); };
struct S { N obj; S(int x) : obj(x) {} };
void k(int);
void k(void *);
void h(int y) { k(y); }

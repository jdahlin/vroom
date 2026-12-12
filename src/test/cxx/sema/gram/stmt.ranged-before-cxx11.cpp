// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [stmt.ranged] (N2930, C++11): clang accepts the range-based for statement
// in C++98 too, with a warning at its ':' (-Wc++11-extensions).
int a[3];
struct R {
  int *begin();
  int *end();
};
int sum(R &r) {
  int s = 0;
  for (int x : a) // expected-warning {{range-based for loop is a C++11 extension}}
    s += x;
  for (int &y : r) // expected-warning {{range-based for loop is a C++11 extension}}
    s += y;
  for (int z : 5) // expected-warning {{range-based for loop is a C++11 extension}}
    s += z;       // expected-error@-1 {{invalid range expression of type 'int'; no viable 'begin' function available}}
  return s;
}

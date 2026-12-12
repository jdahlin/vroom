// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [expr.new]/1, /5: new (T[e]) allocates as new T[e]; a first bound that
// is not constant is counted at run time (clang's warning).
void f(int n) {
  int(*p)[3] = new (int[n][3]); // expected-warning {{when type is in parentheses, array cannot have dynamic size}}
  int *q = new (int[n]); // expected-warning {{when type is in parentheses, array cannot have dynamic size}}
  int *r = new (int[2]);
  delete[] p;
  delete[] q;
  delete[] r;
}
template <typename T> int *g() { return new (int[T::value]); } // expected-warning {{when type is in parentheses, array cannot have dynamic size}}
struct X { static int value; };
int *h() { return g<X>(); } // expected-note {{in instantiation of function template specialization 'g<X>' requested here}}

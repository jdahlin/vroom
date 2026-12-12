// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [class.conv.fct], [class.member.lookup]: a conversion-function-id names
// a conversion function of exactly that type, of the class or a base;
// with none, the class member access names no member.
struct X2 {
  operator int() const;
};
struct B {
  operator long() const;
};
struct D : B {};
struct T1 {
  template <class T> operator T() const;
};
struct CI {
  operator const int() const;
};
long a(X2 x) { return x.operator long(); } // expected-error {{no member named 'operator long' in 'X2'}}
long b(D d) { return d.operator long(); }
long c(T1 t) { return t.operator long(); }
int d(X2 x) { return x.operator int(); }
int e(CI c) { return c.operator int(); } // expected-error {{no member named 'operator int' in 'CI'}}
int f(CI c) { return c.operator const int(); }
template <typename T, typename U> T convert(const U &value) {
  return value.operator T(); // expected-error {{no member named 'operator long' in 'X2'}}
}
void test_convert(X2 x2) {
  convert<int>(x2);
  convert<long>(x2); // expected-note {{instantiation}}
}

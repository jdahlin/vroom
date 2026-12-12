// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [temp.inst]/1: a declaration whose parameter's class specialization is
// ill-formed is ill-formed; an operator on that operand is no further
// rule to refuse.
template <typename T> struct W {
  typename T::type v; // expected-error 2 {{cannot be used prior to '::'}}
  W &operator++();
  W operator++(int);
};
void use_w(W<int> w) { // expected-note {{in instantiation of template class 'W<int>' requested here}}
  w++;
}
void use_x(W<long> x) { // expected-note {{in instantiation of template class 'W<long>' requested here}}
  x++;
  ++x;
}

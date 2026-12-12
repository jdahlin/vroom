// RUN: %clang_cc1 -std=c++98 -Wno-c++11-extensions -fsyntax-only -verify %s
// [over.match.oper], [over.built]/3: ++ or -- of an enumeration, or of a
// class with no operator function for it and no conversion function, has
// no candidate and is ill-formed; a conversion to an lvalue of arithmetic
// type gives the built-in one.  [impl.clang] a class that lost the
// operator to an error clang reported: its use is a follow-on, not
// reported.
enum E { a };
struct C { int v; };
struct K { operator int &(); };
void f(E e) { e++; } // expected-error {{cannot increment expression of enum type 'E'}}
void g(C c) { ++c; } // expected-error {{cannot increment value of type 'C'}}
void h(K k) { k++; --k; }
struct T {
  int v;
  T &operator++();
  T operator++(int) = default; // expected-error {{only special member functions may be defaulted}}
};
void use_t(T t) { t++; ++t; }

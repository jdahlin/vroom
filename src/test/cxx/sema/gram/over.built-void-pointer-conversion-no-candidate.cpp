// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [over.built]/6, /13-15 (PR7851): the built-in subscript, indirection and
// pointer arithmetic take pointers to object types; X's conversions to
// pointers to void are no candidates there, its conversions to unsigned *
// decide.  Unary + takes any pointer: there both pairs are candidates.
struct X {
  operator const void *() const;
  operator void *();
  operator const unsigned *() const;
  operator unsigned *();
};
void f() {
  X x;
  x[0] = 1;
  *x = 0;
  (void)(x - x);
  (void)(x + 1);
}
void g() {
  X x;
  (void)+x; // expected-error {{use of overloaded operator '+' is ambiguous}} expected-note 0+ {{built-in candidate}}
}

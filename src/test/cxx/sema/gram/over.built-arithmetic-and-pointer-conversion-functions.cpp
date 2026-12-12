// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [over.built], [over.match.best]/2 (PR8477): a class converting to an
// arithmetic type and to an object pointer.  The class operand's
// conversions through the two functions are indistinguishable, so the
// other operand decides between the arithmetic and the pointer candidates.
struct Foo {
  operator bool();
  operator const char *();
};
struct L {
  operator long();
  operator const char *();
};
Foo foo;
L l;
long long zero;
long lz;
void ok() {
  (void)(foo + zero);
  (void)(foo - zero);
  (void)(zero + foo);
  (void)(zero - foo);
  (void)(zero[foo]);
  (void)(foo[zero]);
  (void)(foo + 1.0);
  (void)(foo + foo);
  (void)(l - 1);
}
void bad1() { (void)(foo - foo); } // expected-error {{use of overloaded operator '-' is ambiguous}} expected-note 0+ {{built-in candidate}}
void bad2() { (void)(foo + lz); } // expected-error {{use of overloaded operator '+' is ambiguous}} expected-note 0+ {{built-in candidate}}
void bad3() { (void)(l + l); } // expected-error {{use of overloaded operator '+' is ambiguous}} expected-note 0+ {{built-in candidate}}

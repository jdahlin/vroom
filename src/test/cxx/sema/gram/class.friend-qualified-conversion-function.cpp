// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// A friend conversion function names its class's conversion function to
// the same type with the same cv-qualifiers ([class.friend]/5,
// [dcl.meaning]/1); one the class does not declare is an error.
struct A { operator int(); operator char() const; private: int p; }; // expected-note {{candidate function has different qualifiers (expected unqualified but found 'const')}}
struct B {
  friend A::operator int();
  friend A::operator char() const;
};
struct C {
  friend A::operator long(); // expected-error {{friend declaration of 'operator long' does not match any declaration in 'A'}}
  friend A::operator char(); // expected-error {{friend declaration of 'operator char' does not match any declaration in 'A'}}
};

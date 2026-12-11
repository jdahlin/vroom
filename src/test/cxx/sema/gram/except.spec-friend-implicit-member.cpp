// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [except.spec]: the implicit member of a class with no subobject of class
// type is throw(), which a friend declaration of it shall repeat.
struct Z {}; // expected-note {{previous declaration is here}}
class C {
  friend Z::Z() throw();
};
class D {
  friend Z::~Z(); // expected-error {{missing exception specification}}
};

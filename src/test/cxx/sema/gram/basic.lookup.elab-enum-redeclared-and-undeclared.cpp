// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [basic.lookup.elab]/2: an elaborated enum name that finds no declared type
// is ill-formed; enum E; after E's definition is GCC's and clang's
// redeclaration.
enum E { V };
enum E;
E e = V;
struct A {
  enum F { W }; // expected-note {{previous declaration is here}}
  enum F; // expected-warning {{class member cannot be redeclared}}
};
struct s1 {
  enum e1 (*bar)(void); // expected-error {{ISO C++ forbids forward references to 'enum' types}}
};

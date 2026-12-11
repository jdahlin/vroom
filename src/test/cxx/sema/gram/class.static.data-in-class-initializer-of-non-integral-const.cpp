// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [class.static.data]/4: a const static data member that is not constexpr
// has an in-class initializer only of integral or enumeration type (of
// floating-point type, GNU's extension); [class.bit]/1: a typedef declares
// no bit-field.
struct N { N(int); };
struct L { int a; };
class C {
  static const N ci = 0; // expected-error {{static data member of type 'const N' must be initialized out of line}}
  static const L li = L(); // expected-error {{static data member of type 'const L' must be initialized out of line}}
  static const int *const p = 0; // expected-error {{static data member of type 'const int *const' must be initialized out of line}}
  static const int i = 0;
  typedef int E : 1; // expected-error {{typedef member 'E' cannot be a bit-field}}
};

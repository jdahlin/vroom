// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [basic.lookup.qual]/1: the members of the class named before :: are
// looked up; one only declared so far has none.
namespace foo {
class Class1; // expected-note 2 {{forward declaration of 'foo::Class1'}}
class Class2 {
  using ::foo::Class1::Function; // expected-error {{incomplete type 'foo::Class1' named in nested name specifier}}
};
int g() { return Class1::k; } // expected-error {{incomplete type 'foo::Class1' named in nested name specifier}}
class Class1 { public: static const int k = 1; };
int h() { return Class1::k; }
}

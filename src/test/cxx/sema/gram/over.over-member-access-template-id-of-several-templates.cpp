// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// s.g<int> naming two member function templates is no function without a
// call, whatever the target; S::g<int> takes the target's.
struct S {
  template<typename T> static int g(T); // expected-note {{candidate function template}}
  template<typename T> static int g(T, int); // expected-note {{candidate function template}}
} s;
int (*p)(int) = &s.g<int>; // expected-error {{cannot create a non-constant pointer to member function}}
int (*q)(int) = s.g<int>; // expected-error {{cannot create a non-constant pointer to member function}}
void h() {
  s.g<int>(1);
  (void)s.g<int>; // expected-error {{address of overloaded function 'g' cannot be cast to type 'void'}}
}

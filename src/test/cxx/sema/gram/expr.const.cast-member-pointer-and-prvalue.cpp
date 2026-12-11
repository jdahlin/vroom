// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [expr.const.cast]/3: a const_cast between similar pointers to data
// members changes the cv-qualifiers at any level; a pointer to member
// function is no operand of a const_cast.  A class prvalue converts to
// an xvalue by const_cast<T &&>; a scalar prvalue to no reference.
struct A {};
void f() {
  int const A::*const A::*icapcap = 0;
  int A::*A::*iapap = const_cast<int A::*A::*>(icapcap);
  (void)iapap;
  (void)const_cast<A &&>(A()); // expected-warning {{rvalue references are a C++11 extension}}
}
void g() {
  void (A::*mfn)() = 0;
  (void)const_cast<void (A::*)()>(mfn); // expected-error {{const_cast to 'void (A::*)()', which is not a reference, pointer-to-object, or pointer-to-data-member}}
}
void h() {
  (void)const_cast<int &&>(0); // expected-error {{const_cast from rvalue to reference type 'int &&'}} expected-warning {{rvalue references are a C++11 extension}}
}

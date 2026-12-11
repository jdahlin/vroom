// RUN: %clang_cc1 -std=c++11 -fsyntax-only -verify %s
// expected-no-diagnostics
// [basic.lookup.elab], [basic.scope.pdecl]/7.2: an elaborated-type-specifier
// in a class template's member declaration declares no namespace class when
// it names the template's own member class (struct X final {}), a member of
// a base class, or the template itself (its injected-class-name).
namespace own_final {
template <class T> struct S {
  struct X final {};
  void f(struct X *);
};
union X;
} // namespace own_final
namespace base_member {
struct B { struct X {}; };
template <class T> struct S : B {
  void f(struct X *);
};
union X;
} // namespace base_member
namespace injected {
template <class T> struct S { struct S *next; };
S<int> s;
} // namespace injected

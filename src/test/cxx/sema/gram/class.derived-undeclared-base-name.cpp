// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// A base-specifier whose name no declaration has, with or without a
// template-argument-list, in a template's local class and at namespace
// scope: no dependent base can declare it there, so it is the
// declaration's error whatever the names are, not a later step's.
template <typename C> void g(C *) {
  struct L : UnknownBase<C> {}; // expected-error {{no template named 'UnknownBase'}}
}
class T : public NoSuchType {}; // expected-error {{expected class name}}

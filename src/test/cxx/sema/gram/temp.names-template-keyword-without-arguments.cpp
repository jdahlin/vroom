// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// Errors whatever the names are, in statements of a template: a member
// named after ->template with no template-argument-list ([temp.names]/5),
// and a name after a dependent nested-name-specifier without template
// followed by < int > ([temp.names]/4: the < is an operator).  The
// statements are erroneous, not kept as tokens, so the class is
// ill-formed, and what uses it follows from that.
template <typename T> struct B {
  template <typename U> void f(U);
  template <typename U> static int g(U);
};
template <typename T> struct D : B<T> {
  typedef ::B<T> Base;
  void h(Base *p) {
    p->template f(0); // expected-error {{a template argument list is expected after a name prefixed by the template keyword}}
    int x = Base::g<int>(0); // expected-error {{use 'template' keyword to treat 'g' as a dependent template name}}
    (void)x;
  }
};
void use(D<int> d) { (void)d; }

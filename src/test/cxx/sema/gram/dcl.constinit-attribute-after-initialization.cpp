// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [ext:gnu_attributes] require_constant_initialization on an extern
// redeclaration after the variable's definition is ignored with clang's
// warning.  [impl.clang] a reference bound to a member of a temporary with
// a non-trivial destructor, extended, has no constant initializer.
#define ATTR __attribute__((require_constant_initialization)) // expected-note 0+ {{expanded from macro}}
int m = 0; // expected-note {{here}}
extern ATTR int m; // expected-warning {{added after initialization}}
struct NonLit {
  NonLit() : value(0) {}
  ~NonLit() {}
  int value;
};
ATTR const int &nl_subobj_ref = NonLit().value; // expected-error {{variable does not have a constant initializer}} \
  // expected-note {{required by 'require_constant_initialization' attribute here}} \
  // expected-note {{subexpression not valid in a constant expression}}
struct Lit {
  int value;
};
ATTR const int &lit_subobj_ref = Lit().value;

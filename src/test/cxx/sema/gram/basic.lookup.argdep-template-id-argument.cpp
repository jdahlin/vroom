// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// expected-no-diagnostics
// [basic.lookup.argdep]/2: a template-id argument naming function
// templates adds the entities associated with each template's type.
namespace Z { struct Q; void f(void (*)()); }
template <int> Z::Q v();
template <typename> void v();
void a() { f(v<int>); }

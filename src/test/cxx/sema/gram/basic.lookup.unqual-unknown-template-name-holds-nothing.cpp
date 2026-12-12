// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// A declaration that begins with a template-id of a name no lookup finds
// (B<int> *p;) uses it as an unknown template's name: it declares p, not
// B, so the template B declared after it is found by later declarations.
namespace N {
B<int> *p3; // expected-error {{no template named 'B'}}
template <typename> struct B {};
B<int> *p7;
N::B<int> *p8;
} // namespace N

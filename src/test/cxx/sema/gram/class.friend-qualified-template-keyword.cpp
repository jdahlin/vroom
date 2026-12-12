// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [class.friend], [temp.names]/5: a friend elaborated-type-specifier
// whose qualified name has the template keyword before the template-id
// befriends that specialization; outside a template the keyword is a
// C++11 extension.
namespace N {
template <typename T> struct X {};
struct Y {
  friend struct ::N::template X<double>; // expected-warning {{'template' keyword outside of a template}}
};
struct W {
  friend struct ::N::X<char>;
};
}

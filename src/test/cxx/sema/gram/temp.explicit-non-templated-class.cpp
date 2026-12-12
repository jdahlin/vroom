// RUN: %clang_cc1 -std=c++98 -Wc++11-compat -fsyntax-only -verify %s
// [temp.explicit]/3: an explicit instantiation of a class names a
// template's specialization or a member class of one: not a class of a
// namespace, of a plain class or of an explicit specialization.
// [temp.explicit]/2 (C++11): it appears in a namespace enclosing the
// template's; before C++11 clang only warns.
struct X6 {
  struct Inner {}; // expected-note {{here}}
};
template struct X6::Inner; // expected-error {{explicit instantiation of non-templated type 'X6::Inner'}}
template <class T> struct Y {
  struct In {};
};
template <> struct Y<int> {
  struct In2 {}; // expected-note {{here}}
};
template struct Y<int>::In2; // expected-error {{explicit instantiation of non-templated type 'Y<int>::In2'}}
namespace NS {
struct C {}; // expected-note {{here}}
}
template struct NS::C; // expected-error {{explicit instantiation of non-templated type 'NS::C'}}
namespace N2 {
template <class T> struct X5 {
  struct Inner2 {}; // expected-note {{here}}
};
}
namespace N3 {
template struct N2::X5<int>::Inner2; // expected-warning {{explicit instantiation of 'Inner2' not in a namespace enclosing 'N2'}}
}
template struct Y<char>::In;

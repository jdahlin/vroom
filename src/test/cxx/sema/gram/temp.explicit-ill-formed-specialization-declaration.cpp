// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [temp.explicit]/1: an explicit instantiation whose specialization's
// declaration is ill-formed (short::type) is ill-formed itself, not a
// deduction failure (CWG1330).
template <typename T> int f() throw(typename T::type); // expected-error {{type 'short' cannot be used prior to '::' because it has no members}} expected-note {{explicit instantiation refers here}}
template int f<short>(); // expected-note {{in instantiation of}} \
                         // expected-error {{explicit instantiation of undefined function template 'f'}}

// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [temp.explicit]/4, [temp.expl.spec]/1: an explicit instantiation or
// specialization names a specialization of a template; a name that finds
// only functions that are no template, or nothing, names none.
void h(long);
namespace N { void k(int); }
template void h(long); // expected-error {{explicit instantiation of 'h' does not refer to a function template, variable template, member function, member class, or static data member}}
template void N::k(int); // expected-error {{explicit instantiation of 'k' does not refer to a function template, variable template, member function, member class, or static data member}}
template <> void h(long); // expected-error {{no function template matches function template specialization 'h'}}
template void undeclared(int); // expected-error {{explicit instantiation of 'undeclared' does not refer to a function template, variable template, member function, member class, or static data member}}

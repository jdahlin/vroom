// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [temp.inst]/1: T() of a class specialization whose implicit
// instantiation is ill-formed is an error where it is instantiated.
template <typename T> struct C {
  typename T::error e; // expected-error {{type 'float' cannot be used prior to '::' because it has no members}}
};
void d() {
  C<float>(); // expected-note {{in instantiation of template class 'C<float>' requested here}}
}

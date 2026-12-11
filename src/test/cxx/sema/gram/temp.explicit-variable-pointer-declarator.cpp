// RUN: %clang_cc1 -std=c++14 -fsyntax-only -verify %s
// [temp.explicit]/1, [dcl.ptr]: an explicit instantiation of a variable
// template repeats its type, pointer declarators included.
struct C1a {
  template <typename U> static U Data;
  template <typename U> static U *Data<U *>;
};
template <typename T> T *C1a::Data<T *> = new T();
template int *C1a::Data<int *>;
template <typename U> U V; // expected-note {{variable template 'V' declared here}}
template int *const *V<int *const *>;
template int *V<int>; // expected-error {{type 'int *' of explicit instantiation of 'V' does not match expected type 'int'}}

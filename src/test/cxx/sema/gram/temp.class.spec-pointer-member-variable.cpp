// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify -Wno-c++14-extensions %s
// expected-no-diagnostics
// [temp.class.spec]: a member variable template's partial specialization of
// pointer type, defined outside its class by a qualified template-id.
struct C {
  template <typename U> static U Data;
  template <typename U> static U *Data<U *>;
};
template <typename T> T *C::Data<T *> = new T();

// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [temp.inst]/3: an anonymous union of a class template's specialization
// is defined with it (never deferred as a named member class is), so its
// error, a member with a non-trivial copy constructor before C++11
// ([class.union]), makes the specialization ill-formed.
struct CopyCtor { // expected-note {{because no constructor can be used to copy}}
  CopyCtor(CopyCtor &cc) {}
};
template <class A, class B> struct Either {
  bool tag;
  union { // expected-note {{in instantiation of member class}}
    A a;
    B b; // expected-error {{non-trivial copy constructor}}
  };
  Either(const A &a) : tag(true), a(a) {}
};
void fred() {
  Either<int, CopyCtor> copyctor(0); // expected-note {{in instantiation of template}}
  Either<int, int> okay(0);
}

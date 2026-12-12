// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// expected-no-diagnostics
// [temp.mem]/1: a member class of a member class template defined outside
// them, a template-head for each class template of the qualifier; names in
// it are looked up in the class, its bases, then the classes it is a
// member of ([basic.lookup.unqual], CWG591).
template <typename T> struct H {
  typedef T outer;
  template <typename U> struct B {
    typedef int M;
    struct E;
    template <typename F> struct C {
      typedef char M;
      struct D;
      struct P;
    };
  };
};
template <typename T> template <typename U> struct H<T>::B<U>::E {
  M m;
  outer o;
  U u;
};
template <typename T> template <typename U> template <typename F>
struct H<T>::B<U>::C<F>::D : B<U> {
  M m;
  F f[2];
};
template <typename T> template <typename U> template <typename F>
struct H<T>::B<U>::C<F>::P {
  M m;
};
H<short>::B<char>::E e;
H<short>::B<char>::C<long>::D d;
H<short>::B<char>::C<long>::P p;
int check_e[sizeof(e.m) == sizeof(int) && sizeof(e.o) == sizeof(short) ? 1 : -1];
int check_d[sizeof(d.m) == sizeof(int) && sizeof(d.f) == 2 * sizeof(long) ? 1 : -1];
int check_p[sizeof(p.m) == 1 ? 1 : -1];

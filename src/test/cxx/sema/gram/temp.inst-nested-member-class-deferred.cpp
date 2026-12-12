// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [temp.inst]/2: defining a member class of a specialization declares
// its own member classes without defining them; each is defined where
// it must be complete, and only then is its definition's error found.
template <typename T> class X {
public:
  struct C { T &foo(); };
  struct D {
    struct E { T &bar(); }; // expected-error {{cannot form a reference to 'void'}}
    struct F;
  };
};
X<void>::C *c3;
X<void>::D::E *e1;
X<void>::D::E e2; // expected-note {{in instantiation of member class 'X<void>::D::E' requested here}}
X<void>::D::F *f1;
X<int>::D::E e3;
int &r = e3.bar();

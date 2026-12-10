/* [except.spec]/5 of C++14: an overrider allows no exception the
   overridden function's exception-specification does not */
/* diag-flags: -std=c++98 */
/* diag-differs: clang words it "exception specification of overriding function is more lax than base version" */
struct C {};
struct D : C {};
struct E : private C {};
struct A {
  virtual void p() throw(C*);
  virtual void q() throw(C*);
  virtual void r() throw(C&);
  virtual void x() throw(int*);
  virtual void y() throw(const int*);
  virtual void z() throw(int);
};
struct B : A {
  virtual void p() throw(D*);
  virtual void q() throw(E*);
  virtual void r() throw(C*&);
  virtual void x() throw(const int*);
  virtual void y() throw(int*);
  virtual void z() throw(long);
};

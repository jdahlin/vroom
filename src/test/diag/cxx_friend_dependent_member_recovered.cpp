/* [temp.friend]/4: a friend member of a dependent type whose
   nested-name-specifier does not end with a simple-template-id is an
   error, and the class stays usable ([impl.clang]) */
/* diag-differs: clang words it "does not name a class template" */
template<class T> struct A { struct D { void g(); }; };
class C {
  int p;
  template<class T>
  friend void A<T>::D::g();
};
C c;
int x = undeclared;

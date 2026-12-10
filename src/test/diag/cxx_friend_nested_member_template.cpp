/* [temp.friend]/1: a friend member template of a class template with two
   template-heads; [impl.clang] such a friend turns access control off for
   the granting class (-Wunsupported-friend), and the class stays usable */
/* diag-differs: clang warns -Wunsupported-friend at the friend */
template<class T> struct A { template<T U> T i(); };
class C {
  int p;
  template<class T>
  template<T U>
  friend T A<T>::i();
};
C c;
template<class T> template<T U> T A<T>::i() { (void)c.p; return T(); }
int x = undeclared;

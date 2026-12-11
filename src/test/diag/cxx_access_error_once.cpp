// [class.access]: an inaccessible name is one error per use, though the
// analysis resolves the qualifier or checks the member again.
/* diag-differs: clang adds notes at the private declarations and the instantiation */
class A {
  class B {
  public:
    static void f();
  };
  typedef int T;
  enum { x = 1 };
};
void g() { A::B::f(); }
template <class U> struct C { typename U::T t; };
C<A> c;
int y = A::x;

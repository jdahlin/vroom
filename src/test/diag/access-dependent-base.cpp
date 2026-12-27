/* diag-vxx-flags: -std=c++20 */
/* [class.protected]/1: asked of each specialization of a class with a
   dependent base; a class without one is asked where it is written */
class A {
  protected:
    enum C { x };
    struct N {
    };
};
struct B : A {
};
struct Other {
};
template <class T> struct Derived : T {
    A::C c;
};
Derived<B> right;
Derived<Other> wrong;
template <class T> struct Alone {
    A::C c;
};
/* (and a refused member initializer of a function template's class) */
template <class T> void function()
{
    struct Local {
        int k = sizeof(A::N);
    };
    Local local;
}
void call()
{
    function<int>();
}

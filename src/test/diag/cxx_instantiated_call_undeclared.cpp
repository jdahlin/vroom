/* diag-flags: --target=x86_64-linux-gnu -std=c++17 */
/* diag-differs: clang adds a note "in instantiation of member function" at the use */
/* [temp.dep.candidate]/1: a call in an instantiated friend function whose
   name no associated namespace declares by the end of the translation
   unit is ill-formed */
struct B {};
template <class T> struct A : B {
    friend void h(A a) { g(a); }
};
A<int> a;
void test() { h(a); }

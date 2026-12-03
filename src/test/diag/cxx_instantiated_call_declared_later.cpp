/* diag-flags: --target=x86_64-linux-gnu -std=c++17 */
/* [temp.dep.candidate]/1: the point of instantiation is the end of the
   translation unit for ADL: g declared after the use is found */
struct B {};
template <class T> struct A : B {
    friend void h(A a) { g(a); }
};
A<int> a;
void test() { h(a); }
void g(A<int>) {}

/* diag-flags: -x c++ -std=c++20 */
class A {
    typedef int I;
    friend void f();
};
template<A::I N> void f(int) {}

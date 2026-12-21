/* cxx-run-flags: -std=c++20 -fsema2 */
/* [temp.dep.expr]/3: a static member function called through a dependent
   qualifier, a template parameter or an alias of a dependent type */
template<class T> struct A { static int f(int x) { return x + 1; } };
template<class T> struct B {
    typedef A<T> a;
    static int g() { return a::f(0) + T::f(1); }
};
int main() { return B<A<int>>::g() == 3 ? 0 : 1; }

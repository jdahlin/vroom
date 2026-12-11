/* cxx-run-flags: -std=c++98 */
/* [temp.mem.func]/1, [temp.static]/1: members of a member class of a
   member class of a class template, defined outside the classes */
template<typename T> struct A {
  struct B {
    struct C {
      T f(T);
      static T s;
    };
  };
};
template<typename T> T A<T>::B::C::f(T x) { return x + s; }
template<typename T> T A<T>::B::C::s = 3;
int main()
{
    A<int>::B::C c;
    if (c.f(4) != 7)
        return 1;
    if (A<long>::B::C::s != 3)
        return 2;
    return 0;
}

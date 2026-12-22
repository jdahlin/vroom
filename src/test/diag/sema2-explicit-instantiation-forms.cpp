/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [temp.explicit]: the forms an explicit instantiation cannot take, and the
   definitions it needs ([temp.expl.spec]/7's counterpart) */
template <class T> void f(T) {}
template void f<int>(int) {}

struct C {
    struct B {};
};
template class C::B;

template <class T> struct A {
    static int later;
    A();
    template <class U> A(U);
};
/* (defined further on: well-formed) */
template int A<long>::later;
template <class T> int A<T>::later = 1;
/* [class.ctor]/1 */
template <> A<int>::A<int>(int) {}

/* [temp.explicit]/14 */
template <class T> static T internal = T();
extern template int internal<int>;

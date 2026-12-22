/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [temp.mem]/1, [temp.mem.func]/1, [dcl.meaning]/1: definitions outside a
   class template that declare no member of it */
template <class T> struct A {
    template <class U> void g(U);
};
template <class T> void A<T>::g(T) {}
template <class T> template <class U> void A<T>::g(U *) {}
template <class U> void A<U *>::h() {}
struct C {
    template <class U> void g(U);
};
template <class U> void C::g(U *) {}

/* [class.dtor]/1, [class.ctor]/1, [temp.over.link] */
template <class T> struct D {
    ~D();
    D();
    template <class U> struct B;
};
template <class T> D<T>::~C() {}
template <class T> D<T>::D<T>() {}
template <class T> template <class U, class V> struct D<T>::B {};
template <class T> struct E;
template <class T> void E<T>::f() {}

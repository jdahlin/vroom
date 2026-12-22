/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [temp.expl.spec]/15, /16: a 'template<>' for each implicitly instantiated
   specialization around the member, and one for a specialization of a
   member template */
template <class T> struct A {
    void f();
    static int s;
    template <class U> int g(U);
    template <class U> struct B;
    enum E : int;
    struct N {};
};
template <class T> int A<T>::s = 0;
void A<int>::f() {}
int A<long>::s = 1;
template <> int A<int>::g<char>(char) { return 0; }
template <> struct A<int>::B<char> {};
template <> template <> struct A<int>::N {};
template <> template <> void A<char>::f() {}
template <> struct A<short> { void h(); enum F : int; };
template <> void A<short>::h() {}
template <> enum A<short>::F : int { f0 };

/* /7: after its definition, or twice */
template <> enum A<int>::E : int { e0 };
template <> enum A<int>::E : int { e1 };

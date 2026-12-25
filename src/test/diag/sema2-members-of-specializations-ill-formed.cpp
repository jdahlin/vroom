/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [temp.expl.spec]/5, /16: the template-heads of a member defined outside a
   class template's specialization */
template <class T> struct A {
    template <class U> void g(T, U);
    struct B;
    template <class U> struct C {
        void f();
    };
    enum class E : int;
};
template <> struct A<char> {
    template <class U> void g(char, U);
    struct B;
    static char n;
};
struct A<int>::B {};
enum class A<int>::E : int {};
template <class U> void A<int>::g(int, U) {}
template <> template <class U> void A<long>::C<U>::f() {}
template <class U> void A<long>::C<U>::f() {}
template <> template <class U> void A<char>::g(char, U) {}
template <> char A<char>::n = 0;

/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [temp.pre]/6: no template and no specialization has C linkage; a member of
   a class template defined there has C++'s */
template <class T> struct A {
    void f();
    enum class E;
    template <class U> void g();
};
namespace N { template <class T> void h(T); }
extern "C" {
template <class T> void A<T>::f() {}
template <class T> enum class A<T>::E { e };
template <class T> concept Any = true;
template <class T> using Same = T;
template <class T> void N::h(T) {}
template <class T> template <class U> void A<T>::g() {}
void abbreviated(auto);
template <> void A<int>::f();
template <> template <> void A<int>::g<int>();
extern "C++" { template <class T> void fine(T) {} }
namespace M { template <class T> void in_namespace(T); }
}

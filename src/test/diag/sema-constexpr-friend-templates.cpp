/* diag-vxx-flags: -std=c++20  -fsyntax-only */
/* [dcl.constexpr]/1: a friend function template declares the template again,
   with the same constexpr or consteval; a friend specialization does not */
template <class T> constexpr int f(T) { return 1; }
template <class T> int g(T) { return 1; }
template <class T, class U> constexpr int h(T, U) { return 1; }
namespace n
{
template <class T> constexpr int q(T) { return 1; }
} // namespace n
struct M {
    template <class T> constexpr int m(T) { return 1; }
    constexpr int one() { return 1; }
};
class A { friend int f<A>(A); friend constexpr int g<A>(A); };
class B { template <class T> friend int f(T); };
class C { template <class T> friend consteval int f(T); };
class D { template <class T> friend constexpr int g(T); };
class E { template <class T> friend int n::q(T); };
class F { template <class T> friend int M::m(T); friend int M::one(); };
template <class V> class G { template <class T> friend int f(T); };
G<int> of_int;
template <class V> class H { template <class T> friend int h(V, T); };
H<int> ok;

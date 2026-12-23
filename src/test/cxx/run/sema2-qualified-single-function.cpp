/* cxx-run-flags: -std=c++20 -fsema2 */
/* cxx-run-requires: os!=windows */
/* sema2: [abi:expressions], [impl.clang]: a dependent call's qualified name
   that lookup found one function of is that function in the signature (L_Z),
   wherever lookup went for it: a base ([class.member.lookup]), an inline
   namespace, a using-declaration or -directive ([namespace.qual]); of a
   dependent qualifier, once the class template around it is instantiated.
   Several functions, a template or a template-id stay a name (sr). */
struct B {
    static int f(int) { return 2; }
    static int o(int);
    static int o(long);
    template <class T> static int t(T);
};
struct D : B {};
struct U : B {
    using B::f;
};
typedef D Alias;
namespace N
{
inline namespace A
{
int f(int) { return 3; }
}
int two(int);
}
namespace M = N;
namespace Declared { using N::f; }
namespace Directed { using namespace N; }
namespace Both { using N::two; using namespace N; }
namespace Twice { using namespace Both; using namespace Directed; }

template <class T> auto direct(T x) -> decltype(B::f(x)) { return B::f(x); }
template <class T> auto inherited(T x) -> decltype(D::f(x)) { return D::f(x); }
template <class T> auto used(T x) -> decltype(U::f(x)) { return 1; }
template <class T> auto aliased(T x) -> decltype(Alias::f(x)) { return 1; }
template <class T> auto overloaded(T x) -> decltype(D::o(x)) { return 1; }
template <class T> auto member_template(T x) -> decltype(D::t(x)) { return 1; }
template <class T> auto id(T x) -> decltype(D::t<int>(x)) { return 1; }
template int direct<int>(int);
template int inherited<int>(int);
template int used<int>(int);
template int aliased<int>(int);
template int overloaded<int>(int);
template int member_template<int>(int);
template int id<int>(int);

template <class T> auto in_inline(T x) -> decltype(N::f(x)) { return N::f(x); }
template <class T> auto renamed(T x) -> decltype(M::f(x)) { return 1; }
template <class T> auto global(T x) -> decltype(::N::f(x)) { return 1; }
template <class T> auto declared(T x) -> decltype(Declared::f(x)) { return 1; }
template <class T> auto directed(T x) -> decltype(Directed::f(x)) { return 1; }
template <class T> auto twice(T x) -> decltype(Twice::two(x)) { return 1; }
template <class T> auto nested(T x) -> decltype(D::f(N::f(x))) { return 1; }
template int in_inline<int>(int);
template int renamed<int>(int);
template int global<int>(int);
template int declared<int>(int);
template int directed<int>(int);
template int twice<int>(int);
template int nested<int>(int);

template <class T> auto dependent(T) -> decltype(T::f(1)) { return 1; }
template <class T, class V> auto both(V x) -> decltype(T::f(x)) { return 1; }
template int dependent<D>(D);
template int both<D, int>(int);
template <class T> struct Holder {
    template <class V> static auto g(V x) -> decltype(T::f(x)) { return 1; }
};
template int Holder<D>::g<int>(int);
template <class T> struct Own {
    static int own(int);
    template <class V> static auto g(V x) -> decltype(Own::own(x)) { return 1; }
};
template int Own<int>::g<int>(int);
template <class T> struct Derived : B {
    template <class V> static auto g(V x) -> decltype(Derived::f(x))
    {
        return 1;
    }
};
template int Derived<int>::g<int>(int);

/* (declared after `in_inline`, whose lookup did not find it) */
namespace N
{
inline namespace A
{
int f(long);
}
}
template <class T> auto later(T x) -> decltype(N::f(x)) { return 1; }
template int later<int>(int);

int main()
{
    if (inherited(1) != 2 || in_inline(1) != 3)
        return 1;
    return 0;
}

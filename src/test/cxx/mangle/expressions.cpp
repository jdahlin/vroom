/* [abi:expressions] in dependent signatures */
template <int N> struct I {};
template <class T> struct has { static const int value = 1; };
template <int N> void arith(I<N + 1>) {}
template <int N> void unary(I<-N>) {}
template <class T> void sz(I<sizeof(T)>) {}
template <class T> void al(I<alignof(T)>) {}
template <class T> void member_value(I<has<T>::value>) {}
template <class T> auto call(T t) -> decltype(t.size()) { return t.size(); }
struct V {
    int size() { return 0; }
};
template <class... T> void count(I<sizeof...(T)>) {}
template <int N> void cond(I<(N > 1) ? 1 : 2>) {}
template <class T> auto cast(T t) -> decltype(static_cast<long>(t)) { return t; }
void use()
{
    arith<1>(I<2>());
    unary<1>(I<-1>());
    sz<int>(I<4>());
    al<int>(I<4>());
    member_value<int>(I<1>());
    call(V());
    count<int, char>(I<2>());
    cond<2>(I<1>());
    cast(1);
}
// MANGLE: _Z5arithILi1EEv1IIXplT_Li1EEE
// MANGLE: _Z5unaryILi1EEv1IIXngT_EE
// MANGLE: _Z2szIiEv1IIXstT_EE
// MANGLE: _Z2alIiEv1IIXatT_EE
// MANGLE: _Z12member_valueIiEv1IIXsr3hasIT_EE5valueEE
// MANGLE: _Z4callI1VEDTcldtfp_4sizeEET_
// MANGLE: _Z5countIJicEEv1IIXsZT_EE
// MANGLE: _Z4condILi2EEv1IIXqugtT_Li1ELi1ELi2EEE
// MANGLE: _Z4castIiEDTsclfp_ET_

/* [abi:expressions] a callee ::ns::f, f a function template: gs sr ns E f;
   ns::g, g a single function that is no template: clang's L _Z ... E */
namespace qualified_callee {
template <class T> const T &printable(const T &v) { return v; }
int single(int);
} // namespace qualified_callee
struct qualified_callers {
    template <class T>
    static auto global(const T &v)
        -> decltype((void)(::qualified_callee::printable(v)))
    {
    }
    template <class T>
    static auto resolved(const T &v) -> decltype(qualified_callee::single(v))
    {
        return 0;
    }
};
void use_qualified_callers()
{
    qualified_callers::global(1);
    qualified_callers::resolved(1);
}
// MANGLE: _ZN17qualified_callers6globalIiEEDTcvvclgssr16qualified_calleeE9printablefp_EERKT_
// MANGLE: _ZN17qualified_callers8resolvedIiEEDTclL_ZN16qualified_callee6singleEiEfp_EERKT_

/* [impl.clang] a call pattern expanding a pack the enclosing class
   template's partial specialization bound: one resolved call per element,
   L _Z <encoding> E (llvm's unique_function<R(P...)> constructor) */
namespace bound_pack {
template <class T> T &&make();
template <bool, class T = void> struct only_if {};
template <class T> struct only_if<true, T> {
    using type = T;
};
template <class C, class... P>
using callable = typename only_if<sizeof(make<C>()(make<P>()...)) != 0>::type;
template <class T> struct fn;
template <class R, class... P> struct fn<R(P...)> {
    template <class C> fn(C, callable<C, P...> * = nullptr) {}
};
struct call {
    int operator()(int, char) const { return 0; }
};
} // namespace bound_pack
void use_bound_pack() { bound_pack::fn<int(int, char)> f{bound_pack::call()}; }
// MANGLE: _ZN10bound_pack2fnIFiicEEC2INS_4callEEET_PNS_7only_ifIXneszclcl4makeIS5_EEclL_ZNS_4makeIiEEOS5_vEEclL_ZNS7_IcEES8_vEEELi0EEvE4typeE

/* [impl.clang] T{} in a decltype: tl <type> and the default constructor's
   arguments, its default arguments as written (= 0 for a bool is Li0E,
   = -1 ngLi1E, = nullptr LDnE); none for X() or an aggregate */
namespace braced_defaults {
struct flag {
    bool ok;
    flag(bool b = false) : ok(b) {}
};
struct zero {
    zero(bool b = 0) {}
};
struct pair {
    int a, b;
    pair(int x = 3, int y = -1) : a(x), b(y) {}
};
struct pointer {
    pointer(const char *p = nullptr) {}
};
struct plain {
    plain() {}
};
struct aggregate {
    int a;
};
template <class T> auto f(T t) -> decltype(void(t), flag{}) { return {}; }
template <class T> auto z(T t) -> decltype(void(t), zero{}) { return {}; }
template <class T> auto g(T t) -> decltype(void(t), pair{}) { return {}; }
template <class T> auto p(T t) -> decltype(void(t), pointer{}) { return {}; }
template <class T> auto h(T t) -> decltype(void(t), plain{}) { return {}; }
template <class T> auto k(T t) -> decltype(void(t), aggregate{}) { return {}; }
} // namespace braced_defaults
void use_braced_defaults()
{
    braced_defaults::f(1);
    braced_defaults::z(1);
    braced_defaults::g(1);
    braced_defaults::p(1);
    braced_defaults::h(1);
    braced_defaults::k(1);
}
// MANGLE: _ZN15braced_defaults1fIiEEDTcmcvvfp_tlNS_4flagELb0EEET_
// MANGLE: _ZN15braced_defaults1zIiEEDTcmcvvfp_tlNS_4zeroELi0EEET_
// MANGLE: _ZN15braced_defaults1gIiEEDTcmcvvfp_tlNS_4pairELi3EngLi1EEET_
// MANGLE: _ZN15braced_defaults1pIiEEDTcmcvvfp_tlNS_7pointerELDnEEET_
// MANGLE: _ZN15braced_defaults1hIiEEDTcmcvvfp_tlNS_5plainEEET_
// MANGLE: _ZN15braced_defaults1kIiEEDTcmcvvfp_tlNS_9aggregateEEET_

/* [abi:expressions] sizeof...(P) in a return type: sZ and P's position.
   Two templates whose sizeof... are one structure with packs named
   apart, as libc++'s sizeof...(_Tp) and json's make_array's
   sizeof...(Args): each mangled by its own name ([temp.over.link]/5) */
namespace sizeof_pack_return {
template <class T, unsigned long N> struct arr {};
template <class U, class... Tp> arr<U, sizeof...(Tp)> first(Tp...)
{
    return {};
}
template <class T, class... Args> arr<T, sizeof...(Args)> make(Args...)
{
    return {};
}
} // namespace sizeof_pack_return
void use_sizeof_pack_return()
{
    sizeof_pack_return::first<int>(1, 2);
    sizeof_pack_return::make<int>(1, 2, 3);
}
// MANGLE: _ZN18sizeof_pack_return4makeIiJiiiEEENS_3arrIT_XsZT0_EEEDpT0_
// MANGLE: _ZN18sizeof_pack_return5firstIiJiiEEENS_3arrIT_XsZT0_EEEDpT0_

/* [abi:expressions] sizeof of a type that is not instantiation-dependent
   in a value-dependent argument: the size, Lm4E (libc++'s
   __to_chars_integral) */
namespace sizeof_known {
template <bool C, class T = void> struct en {};
template <class T> struct en<true, T> {
    typedef T type;
};
template <unsigned B, class T,
          typename en<(sizeof(T) >= sizeof(unsigned)), int>::type = 0>
int f(T)
{
    return 0;
}
} // namespace sizeof_known
int use_sizeof_known() { return sizeof_known::f<2>(1ul); }
// MANGLE: _ZN12sizeof_known1fILj2EmTnNS_2enIXgestT0_Lm4EEiE4typeELi0EEEiS2_

/* [abi:expressions]: T{e} of a scalar type, tl <type> <expression> E */
namespace braced_scalar {
enum class Color : unsigned char { red, blue };
typedef unsigned long size_type;
template <bool> struct W {};
template <class T> int f1(T, W<(sizeof(T) > size_type{1})> *) { return 0; }
template <class T> int f2(T, W<(sizeof(T) > size_type{})> *) { return 0; }
template <class T> int f3(T, W<(sizeof(T) > unsigned{sizeof(T) - 1})> *) { return 0; }
template <class T> int f4(T, W<(sizeof(T) > static_cast<size_type>(Color{1}))> *) { return 0; }
} // namespace braced_scalar
int use_braced_scalar()
{
    return braced_scalar::f1(1, nullptr) + braced_scalar::f2(1, nullptr) +
           braced_scalar::f3(1, nullptr) + braced_scalar::f4(1, nullptr);
}
// MANGLE: _ZN13braced_scalar2f1IiEEiT_PNS_1WIXgtstS1_tlmLi1EEEEE
// MANGLE: _ZN13braced_scalar2f2IiEEiT_PNS_1WIXgtstS1_tlmEEEE
// MANGLE: _ZN13braced_scalar2f3IiEEiT_PNS_1WIXgtstS1_tljmistS1_Li1EEEEE
// MANGLE: _ZN13braced_scalar2f4IiEEiT_PNS_1WIXgtstS1_scmtlNS_5ColorELi1EEEEE

/* [impl.clang]: ad and the member, of a pointer to member in an expression */
namespace member_address
{
struct S { int m; void f(); };
template <bool> struct W {};
constexpr bool data(int S::*) { return true; }
constexpr bool function(void (S::*)()) { return true; }
template <class T> void a(T, W<(sizeof(T) && data(&S::m))> *) {}
template <class T> void b(T, W<(sizeof(T) && function(&S::f))> *) {}
void use()
{
    a(1, nullptr);
    b(1, nullptr);
}
}
// MANGLE: _ZN14member_address1aIiEEvT_PNS_1WIXaastS1_clL_ZNS_4dataEMNS_1SEiEadL_ZNS3_1mEEEEEE
// MANGLE: _ZN14member_address1bIiEEvT_PNS_1WIXaastS1_clL_ZNS_8functionEMNS_1SEFvvEEadL_ZNS3_1fEvEEEEE

/* objects of a member class of the class template, written in a member
   template's signature: the class's arguments known, its own not */
template <class P> struct WrittenObjects {
    struct Empty {};
    struct One {
        int a;
    };
    struct Made {
        Made(int);
    };
    template <class Q = P>
    static auto empty(int x) -> decltype(Q::take(Empty{}, x))
    {
        return 0;
    }
    template <class Q = P>
    static auto one(int x) -> decltype(Q::take(One{1}, x))
    {
        return 0;
    }
    template <class Q = P>
    static auto made(int x) -> decltype(Q::take(Made(1), x))
    {
        return 0;
    }
};
struct TakesObjects {
    template <class T> static int take(T, int);
};
// MANGLE: _ZN14WrittenObjectsI12TakesObjectsE5emptyIS0_EEDTclsrT_4taketlNS1_5EmptyEEfp_EEi
// MANGLE: _ZN14WrittenObjectsI12TakesObjectsE3oneIS0_EEDTclsrT_4taketlNS1_3OneELi1EEfp_EEi
// MANGLE: _ZN14WrittenObjectsI12TakesObjectsE4madeIS0_EEDTclsrT_4takecvNS1_4MadeELi1Efp_EEi
int use_written_objects()
{
    return WrittenObjects<TakesObjects>::empty(0) +
           WrittenObjects<TakesObjects>::one(0) +
           WrittenObjects<TakesObjects>::made(0);
}

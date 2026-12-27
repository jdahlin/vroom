/* [abi:mangle.template-param], [abi:mangle.template-arg],
   [abi:mangling.literal]: instantiated by calls */
template <class T> void f(T) {}
template <class T, class U> T g(U) { return T(); }
template <int N> void value() {}
template <bool B> void flag() {}
template <unsigned long N> void wide() {}
template <class... T> void pack(T...) {}
template <class T> struct box {};
template <template <class> class P> void tt(P<int>) {}
int object;
template <int *P> void address() {}
template <class T> struct outer {
    template <class U> void member(U) {}
};
template <class T> auto ret(T t) -> decltype(t + 1) { return t + 1; }
template <class T> void ref(T &&) {}
void use()
{
    f(1);
    f("s");
    g<int>('c');
    value<3>();
    value<-4>();
    flag<true>();
    wide<5ul>();
    pack(1, 'c');
    pack();
    tt<box>(box<int>());
    address<&object>();
    outer<int>().member('c');
    ret(1);
    ref(object);
}
// MANGLE: _Z1fIiEvT_
// MANGLE: _Z1fIPKcEvT_
// MANGLE: _Z1gIicET_T0_
// MANGLE: _Z5valueILi3EEvv
// MANGLE: _Z5valueILin4EEvv
// MANGLE: _Z4flagILb1EEvv
// MANGLE: _Z4wideILm5EEvv
// MANGLE: _Z4packIJicEEvDpT_
// MANGLE: _Z4packIJEEvDpT_
// MANGLE: _Z2ttI3boxEvT_IiE
// MANGLE: _Z7addressIXadL_Z6objectEEEvv
// MANGLE: _ZN5outerIiE6memberIcEEvT_
// MANGLE: _Z3retIiEDTplfp_Li1EET_
// MANGLE: _Z3refIRiEvOT_

/* [impl.clang] an alias template's specialization of dependent arguments
   whose type-id is not dependent: the type-id's value arguments that name
   the alias's parameters stay expressions, substituted (sizeof...(R) is
   sZ and R's position in the alias, N its argument, sizeof(R) of R = int
   the size); the parameter's name alone is its argument, and a
   template-id in a nested-name-specifier is evaluated */
namespace kept_alias {
template <bool> struct Impl {};
template <int> struct I {};
template <class T> struct same {};
template <class F, class... R> using or6 = Impl<sizeof...(R) != 0>;
template <class F, class... R> using one = Impl<sizeof...(R) == 1>;
template <class F, class... R> using count = I<sizeof...(R)>;
template <class F, class R> using sized = Impl<sizeof(R) != 0>;
template <class F, int N> using plus = I<N + 1>;
template <class F, int N> using same_n = I<(N)>;
template <class F, int N> using negated = I<-N>;
template <bool C, class R = void> struct en {};
template <class R> struct en<true, R> {
    typedef R type;
};
template <class F, class... R>
using nested = typename en<sizeof...(R) == 1, int>::type;
template <class O> int g1(O, or6<same<O>, int>) { return 1; }
template <class O> int g2(O, or6<int, int>) { return 1; }
template <class O> int g3(O, or6<O>) { return 1; }
template <class O> int g4(O, one<O, int, char>) { return 1; }
template <class O> int g5(O, count<O, int, int>) { return 1; }
template <class O> int g6(O, sized<O, int>) { return 1; }
template <class O> int g7(O, plus<O, 3>) { return 1; }
template <class O> int g8(O, same_n<O, 3>) { return 1; }
template <class O> int g9(O, negated<O, 3>) { return 1; }
template <class O> int g10(O, nested<O, int>) { return 1; }
} // namespace kept_alias
namespace alias_in_type {
template <bool> struct Impl {};
template <class T> struct Box {};
template <class...> using void_t = void;
template <class F, class... R> using or6 = Impl<sizeof...(R) != 0>;
template <class F, class... R> using boxed = Box<Impl<sizeof...(R) == 1>>;
template <class T> using intp = int*;
using yes = Impl<true>;
template <class O> int h1(O, void_t<O>*, void_t<O>*) { return 1; }
template <class O> int h2(O, or6<O, int>, or6<O, char>, yes) { return 1; }
template <class O> int h3(O, or6<O, int>*, or6<O, int>) { return 1; }
template <class O> int h4(O, int (*)(or6<O, int>)) { return 1; }
template <class O> int h5(O, const or6<O, int>&, const or6<O, int>&) { return 1; }
template <class O> int h6(O, boxed<O, int>) { return 1; }
template <class O> int h7(O, Box<or6<O, int>>, Box<yes>) { return 1; }
template <class O> int h8(O, const void_t<O>*, const void_t<O>*) { return 1; }
template <class O> int h9(O, or6<O, int> (&)[3], or6<O, int>) { return 1; }
template <class O> int h10(O, intp<O>*, intp<O>) { return 1; }
int f(yes);
} // namespace alias_in_type
void use_alias_in_type()
{
    alias_in_type::yes t, a[3];
    alias_in_type::Box<alias_in_type::yes> b;
    int *p = nullptr;
    alias_in_type::h1(1, p, p);
    alias_in_type::h2(1, t, t, t);
    alias_in_type::h3(1, &t, t);
    alias_in_type::h4(1, alias_in_type::f);
    alias_in_type::h5(1, t, t);
    alias_in_type::h6(1, b);
    alias_in_type::h7(1, b, b);
    alias_in_type::h8(1, p, p);
    alias_in_type::h9(1, a, t);
    alias_in_type::h10(1, &p, p);
}
// MANGLE: _ZN13alias_in_type2h1IiEEiT_PvPv
// MANGLE: _ZN13alias_in_type2h2IiEEiT_NS_4ImplIXnesZT0_Li0EEEES3_S3_
// MANGLE: _ZN13alias_in_type2h3IiEEiT_PNS_4ImplIXnesZT0_Li0EEEES3_
// MANGLE: _ZN13alias_in_type2h4IiEEiT_PFiNS_4ImplIXnesZT0_Li0EEEEE
// MANGLE: _ZN13alias_in_type2h5IiEEiT_RKNS_4ImplILb1EEERKS3_
// MANGLE: _ZN13alias_in_type2h6IiEEiT_NS_3BoxINS_4ImplILb1EEEEE
// MANGLE: _ZN13alias_in_type2h7IiEEiT_NS_3BoxINS_4ImplIXnesZT0_Li0EEEEEES5_
// MANGLE: _ZN13alias_in_type2h8IiEEiT_PKvPS2_
// MANGLE: _ZN13alias_in_type2h9IiEEiT_RA3_NS_4ImplIXnesZT0_Li0EEEES3_
// MANGLE: _ZN13alias_in_type3h10IiEEiT_PPiS2_
void use_kept_alias()
{
    int a;
    kept_alias::g1(&a, kept_alias::Impl<true>());
    kept_alias::g2(&a, kept_alias::Impl<true>());
    kept_alias::g3(&a, kept_alias::Impl<false>());
    kept_alias::g4(&a, kept_alias::Impl<false>());
    kept_alias::g5(&a, kept_alias::I<2>());
    kept_alias::g6(&a, kept_alias::Impl<true>());
    kept_alias::g7(&a, kept_alias::I<4>());
    kept_alias::g8(&a, kept_alias::I<3>());
    kept_alias::g9(&a, kept_alias::I<-3>());
    kept_alias::g10(&a, 1);
}
// MANGLE: _ZN10kept_alias2g1IPiEEiT_NS_4ImplIXnesZT0_Li0EEEE
// MANGLE: _ZN10kept_alias2g2IPiEEiT_NS_4ImplILb1EEE
// MANGLE: _ZN10kept_alias2g3IPiEEiT_NS_4ImplIXnesZT0_Li0EEEE
// MANGLE: _ZN10kept_alias2g4IPiEEiT_NS_4ImplIXeqsZT0_Li1EEEE
// MANGLE: _ZN10kept_alias2g5IPiEEiT_NS_1IIXsZT0_EEE
// MANGLE: _ZN10kept_alias2g6IPiEEiT_NS_4ImplIXneLm4ELi0EEEE
// MANGLE: _ZN10kept_alias2g7IPiEEiT_NS_1IIXplLi3ELi1EEEE
// MANGLE: _ZN10kept_alias2g8IPiEEiT_NS_1IILi3EEE
// MANGLE: _ZN10kept_alias2g9IPiEEiT_NS_1IIXngLi3EEEE
// MANGLE: _ZN10kept_alias3g10IPiEEiT_i

/* the constraint of a placeholder return type names the member template's own
   parameters, as its parameter list does */
namespace constrained_result
{
template <class T, class U> concept C = true;
template <class T> struct X {};
template <class T> struct M {
    template <class U> C<U> auto m(U) { return 1; }
    template <class U> C<X<U>> decltype(auto) n(U) { return 1; }
};
void use()
{
    M<int> m;
    m.m(2);
    m.n('c');
}
}
// MANGLE: _ZN18constrained_result1MIiE1mIiEEDkNS_1CIT_EES4_
// MANGLE: _ZN18constrained_result1MIiE1nIcEEDKNS_1CINS_1XIT_EEEES5_

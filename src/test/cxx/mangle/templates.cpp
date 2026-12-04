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

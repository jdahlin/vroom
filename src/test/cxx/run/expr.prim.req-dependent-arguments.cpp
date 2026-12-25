/* cxx-run-flags: -std=c++20 -fsema2 */
// std: c++20
// [expr.prim.req]: a requires-expression in an alias template or a default
// template-argument, named with arguments that are still dependent, is decided
// when those are known; so are its nested, compound and type requirements.
template<class T,class U>concept Same=__is_same(T,U);
template<class T,class U=T*>concept PtrTo=__is_same(U,T*);
template<bool B>struct C{static constexpr int v=B;};
struct A{}; struct Z{int zz;};
// packs
template<class...T>using P=C<requires(T...t){(t.zz+...);}>;
template<class...T>int p(T...){return P<T...>::v;}
template<class...T>using Q=C<requires{requires((sizeof(T)==4)&&...);}>;
template<class...T>int q(T...){return Q<T...>::v;}
// depth collision
template<class F>using S1=C<requires(int i){{i}->Same<F>;}>;
template<class F>using S2=C<requires(F f){{f}->PtrTo;{f.zz}noexcept->Same<int&>;}>;
struct M{template<class U>static int m(U){return S1<U&>::v*2+S2<U>::v;}};
template<class T>struct N{template<class U>static int m(U){return S1<U&>::v*4+S1<T&>::v*2+S2<U>::v;}};
// one type
template<class F>using V=C<requires(F f){f.zz;}>;
template<class F>V<F>*same(F){V<F>x;V<F>*r=&x;return r==&x?nullptr:r;}
template<class F>V<F> redeclared(F);
template<class F>V<F> redeclared(F){return {};}
// nested, or, not
template<class F>using R=C<requires{requires (sizeof(F)>100)||requires(F f){f.zz;};requires !requires(F f){f.qq;};}>;
template<class F>int r(F){return R<F>::v;}
// default argument naming another
template<class T,bool B=requires(T t){t.zz;}>struct D:C<B>{};
template<class T>using DD=D<T>; template<class T>int dd(T){return DD<T>::v;}
template<class T>int dp(D<T>*){return D<T>::v;}
// variable template, enable
template<class T>constexpr bool has=requires(T t){t.zz;};
template<class T>using HV=C<has<T>>; template<class T>int hv(T){return HV<T>::v;}
// generic lambda signature
template<class T>int gl(T t){auto g=[](auto x)->C<requires{x.zz;t0(x);}>{return{};};(void)g;auto h=[](auto x)->C<requires{x.zz;}>{return{};};return decltype(h(A{}))::v*2+decltype(h(Z{}))::v;}
template<class T,class U,bool B>struct choose{using type=T;}; template<class T,class U>struct choose<T,U,false>{using type=U;};
template<class T>struct Holder{typename choose<long,char,requires(T t){t.size();}>::type member;};
static_assert(sizeof(Holder<A>)==1);
template<class F>using Large=C<requires{requires sizeof(F)>100;}>; template<class F>int large(F){return Large<F>::v;}
template<class F>using Adds=C<requires(F t){{t+1}->Same<int>;}>; template<class F>int adds(F){return Adds<F>::v;}
struct Big{char c[200];};
int main()
{
    if(p(Z{})!=1||p(A{})!=0||p()!=0)return 1;
    if(q(1)!=1||q('a')!=0)return 2;
    if(M::m(1)!=2||M::m(Z{})!=0||N<int>::m(2L)!=2||N<int>::m(Z{})!=2)return 3;
    if(same(1)!=nullptr||decltype(redeclared(A{}))::v||!decltype(redeclared(Z{}))::v)return 4;
    if(r(A{})||!r(Z{}))return 5;
    if(dd(A{})||!dd(Z{})||!dp((D<Z>*)0))return 6;
    if(!hv(Z{})||hv(A{})||gl(1)!=1)return 7;
    if(large(1)||!large(Big{})||!adds(1)||adds(1L))return 8;
    return 0;
}

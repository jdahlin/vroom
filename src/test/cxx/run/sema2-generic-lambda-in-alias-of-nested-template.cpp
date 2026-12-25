/* cxx-run-flags: -std=c++20 -fsema2 */
/* [temp.alias]/2, [temp.param]: an alias's requires-expression with a generic
   lambda, named with the parameters of templates nested one, two and three
   deep and in another order: the lambda's own parameters are after theirs, and
   its constraints, defaults and body name the alias's arguments */
template <bool B> struct bc { static constexpr bool v = B; };
#define S(...) static_assert(__VA_ARGS__)
namespace depth
{
template<class T>using A=bc<requires(T t){[](auto a)->decltype(a+1){return a;}(t);}>;
template<class T>struct O{template<class U>struct I{A<U> a;A<T> b;}; template<class U>static constexpr int g(U){return A<U>::v;}
 template<class U>static constexpr int gt(U){return A<T>::v;}
 template<class U>static constexpr bool w=A<U>::v; template<class U>static constexpr bool wt=A<T>::v;};
S(decltype(O<int>::I<int>::a)::v);
S(decltype(O<int>::I<int>::b)::v);
S(O<int>::g(1));
S(O<int>::gt(1));
S(O<int>::w<int>);
S(O<int>::wt<int>);
struct NA{};
S(!decltype(O<int>::I<NA>::a)::v);
S(!O<NA>::gt(1));
S(O<NA>::g(1));
}
namespace constrained
{
template<class T>concept Big=sizeof(T)>1;
template<class T>using B=bc<requires(T t){[]<class U>(U*,int){}(&t,1);}>;
template<class T>using C=bc<requires(T t){[](Big auto a){return a;}(t);}>;
template<class T>using D=bc<requires(T t){[]<class U>(U a)requires Big<U>{return a;}(t);}>;
template<class T>struct O{template<class U>struct I{B<U> b;C<U> c;D<U> d;B<T> bt;C<T> ct;D<T> dt;};
 template<class U>struct J{template<class V>struct K{B<V> b;C<V> c;D<V> d;B<T> bt;C<U> ct;};};};
S(decltype(O<int>::I<int>::b)::v);
S(decltype(O<int>::I<int>::c)::v);
S(decltype(O<int>::I<int>::d)::v);
S(!decltype(O<int>::I<char>::c)::v);
S(!decltype(O<int>::I<char>::d)::v);
S(decltype(O<int>::I<char>::bt)::v);
S(decltype(O<int>::I<char>::ct)::v);
S(decltype(O<int>::I<char>::dt)::v);
S(decltype(O<int>::J<char>::K<int>::b)::v);
S(decltype(O<int>::J<char>::K<int>::c)::v);
S(decltype(O<int>::J<char>::K<int>::d)::v);
S(!decltype(O<int>::J<char>::K<int>::ct)::v);
}
namespace outer_only
{
template<class T>concept Big=sizeof(T)>1;
template<class T>using A=bc<requires(T t){[](auto q)requires Big<T>{}(t);}>;
template<class T>struct H{A<T> a;template<class U>struct I{A<U> a;A<T>b;};};
S(A<int>::v);S(!A<char>::v);
S(decltype(H<int>::a)::v);
S(!decltype(H<char>::a)::v);
S(decltype(H<char>::I<int>::a)::v);
S(!decltype(H<char>::I<int>::b)::v);
}
namespace swapped
{
template<class T>concept Big=sizeof(T)>1;
template<class A,class B>concept Same=__is_same(A,B);
// the alias's own parameters in another order than the user's
template<class P,class Q>using A=bc<requires(P p){[](auto q)requires Big<Q>{return q;}(p);}>;
template<class P,class Q>using C=bc<requires(P p){[](Same<P> auto q){return q;}(p);}>;
template<class P,class Q>using D=bc<requires(P p){{[](auto q){return Q();}(p)}->Same<Q>;}>;
template<class P,class Q>using E=bc<requires(P p){[]<class U=Q>()requires Big<U>{}();}>;
template<class P,class Q>using F=bc<requires(P p){[](auto a){return [](auto b)requires(sizeof(b)==sizeof(P)){return b;}(a);}(p);}>;
template<class P,int N>using G=bc<requires(P p){[]<int M>(P(&)[M])requires(M>N){}((P(&)[3])p);}>;
template<class P,class...R>using V=bc<requires(P p){[]<class...X>(P,X...)requires(sizeof...(X)==sizeof...(R)){}(p,p,p);}>;
template<class X,class Y>struct H{
  A<Y,X> a;C<Y,X> c;D<Y,X> d;E<Y,X> e;F<Y,X> f;G<Y,2> g;G<Y,3> g3;V<Y,X,X> w;V<Y,X> w1;
  template<class Z>struct I{A<Z,X> a;A<X,Z> b;C<Z,Y> c;D<Z,X> d;E<X,Z> e;E<Z,X> e2;F<Z,X> f;G<Z,2>g;G<Z,3>g3;V<Z,X,Y> w;V<Z,Y> w1;};
  template<class Z>static constexpr int fn(){return A<Z,X>::v+2*A<X,Z>::v+4*F<Z,X>::v+8*E<X,Z>::v+16*D<Z,X>::v;}
};
using h=H<int,char>;using k=H<char,int>;
S(decltype(h::a)::v);S(!decltype(k::a)::v);S(decltype(h::c)::v);S(decltype(h::d)::v);S(decltype(k::d)::v);S(decltype(h::e)::v);S(!decltype(k::e)::v);S(decltype(h::f)::v);S(decltype(h::g)::v);S(!decltype(h::g3)::v);S(decltype(h::w)::v);S(!decltype(h::w1)::v);
using hi=h::I<char>;using ki=k::I<int>;
S(decltype(hi::a)::v);S(!decltype(hi::b)::v);S(decltype(ki::b)::v);S(!decltype(ki::a)::v);S(decltype(hi::c)::v);S(decltype(hi::d)::v);S(!decltype(hi::e)::v);S(decltype(hi::e2)::v);S(decltype(ki::e)::v);S(!decltype(ki::e2)::v);S(decltype(hi::f)::v);S(decltype(ki::f)::v);S(decltype(hi::g)::v);S(!decltype(hi::g3)::v);S(decltype(hi::w)::v);S(!decltype(hi::w1)::v);
S(h::fn<char>()==1+4+16);S(k::fn<int>()==2+4+8+16);
}
namespace in_body
{
template<class A,class B>concept Same=__is_same(A,B);
template<class T>using A=bc<requires(T t){{[](auto q){return T();}(1)}->Same<T>;}>;
template<class T>struct H{A<T> a;};
static_assert(decltype(H<int>::a)::v);
template<class T>constexpr bool w=A<T>::v;
static_assert(w<int>);
template<class T>constexpr int f(){return A<T>::v;}
static_assert(f<int>());
}
int main() {}

/* cxx-run-flags: -std=c++20 */
/* cxx-run-requires: os!=windows */
/* (a name that is refused there) */
/* [temp.alias]/2, [expr.prim.lambda.closure]: lambda-expressions of alias
   templates: named with known arguments in a template, through another alias
   or a member alias template, three templates deep, with a static local, a
   constant argument, an exception specification, a trailing return type.
   Each is run() and its value.  (The constraint of `constrained_*` is the
   alias's argument's: clang takes the outer template's, GCC does not.) */
template<bool B>struct bc{static constexpr bool v=B;};
struct E0{};
template<class T>concept Big=sizeof(T)>1;
template<class A,class B>constexpr bool same=false;
template<class A>constexpr bool same<A,A> =true;
namespace case1
{
template<class T>using X=bc<requires(T t){[](auto a){return a;}(t);}>;template<class T>int g(){return X<int>::v;} int run(){return g<int>();}
}
namespace case2
{
template<class T>using X=bc<requires(T t){[](T a){return a;}(t);}>;template<class T>struct M{X<int> c;}; int run(){return M<int>().c.v;}
}
namespace case3
{
template<class T>using X=bc<requires(T t){[]<class Q>(Q q,Q r=Q()){return r;}(1);}>; template<class T>struct O{template<class U>struct H{X<U>a;};}; int run(){return decltype(O<int>::H<E0>::a)::v;}
}
namespace case4
{
template<class T>using X=bc<requires(T t){[](auto q,T r=T()){return r;}(1);}>; template<class T>struct O{template<class U>struct H{X<U>a;};}; int run(){return decltype(O<int>::H<E0>::a)::v;}
}
namespace case5
{
template<class T>using X=bc<requires(T t){[]<class Q,class R=decltype(Q()+T())>(Q q,R r=R()){return r;}(1);}>; template<class T>struct O{template<class U>struct H{X<U>a;};}; int run(){return decltype(O<int>::H<char>::a)::v;}
}
namespace case6
{
template<class T>using St=bc<requires(T t){[](auto a){return a;}(t);}>; template<class T>St<T> f(T){return {};} int run(){return f(1).v;}
}
namespace case7
{
template<class T>using St=bc<requires(T t){[](auto a){return a;}(t);}>; template<class T>void f(St<T>,T){} int run(){f(bc<true>(),1);return 1;}
}
namespace constrained_char
{
template<class T>using L=decltype([](auto x)requires Big<T>{return x+1;}); template<class T>struct O{template<class U>static int g(){return requires{L<U>{}(1);};}}; int run(){return O<int>::g<char>();}
}
namespace constrained_int
{
template<class T>using L=decltype([](auto x)requires Big<T>{return x+1;}); template<class T>struct O{template<class U>static int g(){return requires{L<U>{}(1);};}}; int run(){return O<char>::g<int>();}
}
namespace constrained_one_level
{
template<class T>using L=decltype([](auto x)requires Big<T>{return x+1;}); template<class U>int g(){return requires{L<U>{}(1);};} int run(){return g<char>()+2*g<int>();}
}
namespace case11
{
template<class T>using X=decltype([](auto a,T b=T(3)){return sizeof(T)+b;}); template<class T>using Y=X<T>; template<class T>struct O{template<class U>static int g(){return Y<U>()(1);}}; int run(){return O<char>::g<int>();}
}
namespace case12
{
template<class T>struct S{template<class V>using X=decltype([](auto a,V b=V(3)){return sizeof(T)*10+sizeof(V)+b;});}; template<class T>struct O{template<class U>static int g(){return typename S<T>::template X<U>()(1);}}; int run(){return O<char>::g<int>();}
}
namespace case13
{
template<class T>using X=decltype([](auto a){return sizeof(T)+sizeof(a);}); template<class A>struct O{template<class B>struct P{template<class C>static int g(){return X<A>()('a')*16+X<B>()('a')*4+X<C>()('a');}};}; int run(){return O<char>::P<short>::g<int>();}
}
namespace case14
{
template<class T>using X=decltype([](auto a){return [=](auto b,T c=T(2)){return sizeof(T)+sizeof(a)+sizeof(b)+c;};}); template<class A>struct O{template<class B>static int g(){return X<B>()('a')(1);}}; int run(){return O<char>::g<int>();}
}
namespace case15
{
template<class T>using X=decltype([](auto a,T b=T(2)){return sizeof(T)+b;}); int run(){return [](auto q){return [](auto r){return X<decltype(r)>()(1)+10*X<decltype(1)>()(1);}(q);}('a');}
}
namespace case16
{
template<class T>using X=bc<requires(T t){[](auto a,T b=T()){return b;}(t);}>; template<class T,class=X<T>>struct Z{static constexpr int n=1;}; template<class T>struct Z<T*,X<T>>{static constexpr int n=2;}; template<class T>int g(){return Z<T,bc<true>>::n+4*Z<T*,bc<true>>::n;} int run(){return g<int>();}
}
namespace case17
{
template<class T>using X=decltype([](auto a){static int n=sizeof(T);return n++;}); template<class T>struct O{template<class U>static int g(){X<U> x;x(1);x(1);return x(1)+10*X<int>()(1);}}; int run(){return O<char>::g<short>();}
}
namespace case18
{
template<class T,int N>using X=decltype([](auto a,int k=N){return k+sizeof(T);}); template<class T>struct O{template<int M>static int g(){return X<T,M>()(1)+X<T,2>()(1);}}; int run(){return O<char>::g<40>();}
}
namespace case20
{
template<class T>using X=decltype([i=T(5)](auto a)mutable{return i++;}); template<class T>struct O{template<class U>static int g(){return requires(X<U> x){x(1);};}}; int run(){return O<char>::g<int>();}
}
namespace case21
{
template<class T>using X=decltype([](auto a)noexcept(sizeof(T)>1){return a;}); template<class T>struct O{template<class U>static int g(){return noexcept(X<U>()(1))+2*noexcept(X<int>()(1));}}; int run(){return O<int>::g<char>();}
}
namespace case22
{
template<class T>using X=decltype([](auto a)->T{return a;}); template<class T>struct O{template<class U>static int g(){return same<decltype(X<U>()(1)),U>+2*same<decltype(X<T>()(1)),T>+4*same<decltype(X<int>()(1)),int>;}}; int run(){return O<int>::g<char>();}
}
namespace case23
{
template<class T>struct O{template<class V>using X=decltype([](auto a,V v=V(2)){return sizeof(T)*8+v;}); template<class U>static int g(){return X<U>()(1);} int h(){return X<int>()(1);}}; int run(){return O<char>::g<int>()+O<short>().h();}
}
namespace case24
{
template<class T>concept C=requires(T t){[](auto a,T b=T()){return b;}(t);}; template<class T>struct O{template<class U>static int g()requires C<U>{return 1;}template<class U>static int g(){return 2;}}; struct ND{ND(int);}; int run(){return O<char>::g<int>()+10*O<char>::g<ND>();}
}
namespace case26
{
template<class T>using X=decltype([](auto a,T b=T())noexcept(sizeof(b)>1&&sizeof(a)>1){return a;}); template<class T>struct O{template<class U>static int g(){return noexcept(X<U>()(1))+2*noexcept(X<int>()(1))+4*noexcept(X<T>()('a'));}}; int run(){return O<int>::g<char>()+8*O<char>::g<int>();}
}
namespace case27
{
template<class T>using X=decltype([](T a)noexcept(noexcept(T(a))){return 1;}); struct TH{TH();TH(const TH&);}; template<class T>struct O{template<class U>static int g(){return noexcept(X<U>()(*(U*)0))+2*noexcept(X<int>()(1));}}; int run(){return O<int>::g<char>()+8*O<char>::g<TH>();}
}
/* (the alias is asked where it is named: as that member may) */
namespace member_access
{
template<class T>using X=typename T::P; class R{using P=int;public:template<class U>static int g(){X<R> x=3;return x;}static int h(){X<R> x=3;return x;}}; int run(){return R::g<int>()+R::h();}
}
namespace friend_access
{
template<class T>using X=typename T::P; class R{using P=int;template<class U>friend int fr(U);}; template<class U>int fr(U){X<R> x=5;return x;} int run(){return fr(1);}
}
/* (known arguments: one closure type of the function template) */
namespace one_static_local
{
template<class T>using X=decltype([](T a){static int n=0;return ++n;}); template<class U>int g(){X<int> x;return x(1);} template<class U>int h(){X<int> x;return x(1);} int run(){g<int>();g<int>();return g<int>()*10+g<char>()+h<int>();}
}
int main()
{
    if (case1::run() != 1)
        return 1;
    if (case2::run() != 1)
        return 2;
    if (case3::run() != 1)
        return 3;
    if (case4::run() != 1)
        return 4;
    if (case5::run() != 1)
        return 5;
    if (case6::run() != 1)
        return 6;
    if (case7::run() != 1)
        return 7;
    if (constrained_char::run() != 0)
        return 8;
    if (constrained_int::run() != 1)
        return 9;
    if (constrained_one_level::run() != 2)
        return 10;
    if (case11::run() != 7)
        return 11;
    if (case12::run() != 17)
        return 12;
    if (case13::run() != 49)
        return 13;
    if (case14::run() != 11)
        return 14;
    if (case15::run() != 63)
        return 15;
    if (case16::run() != 9)
        return 16;
    if (case17::run() != 44)
        return 17;
    if (case18::run() != 44)
        return 18;
    if (case20::run() != 1)
        return 20;
    if (case21::run() != 2)
        return 21;
    if (case22::run() != 7)
        return 22;
    if (case23::run() != 28)
        return 23;
    if (case24::run() != 21)
        return 24;
    if (case26::run() != 26)
        return 26;
    if (case27::run() != 19)
        return 27;
    if (member_access::run() != 6)
        return 40;
    if (friend_access::run() != 5)
        return 41;
    if (one_static_local::run() != 35)
        return 42;
}

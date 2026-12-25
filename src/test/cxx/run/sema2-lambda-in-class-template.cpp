/* cxx-run-flags: -std=c++20 -fsema2 */
/* [temp.inst], [expr.prim.lambda.closure]: a generic lambda in each place of a
   class template a lambda-expression can stand in: a default member
   initializer, a friend and a friend template defined in the class, a default
   argument, an exception specification, a static member's initializer, a
   bit-field's width, an enumerator, an alignment, a static_assert, a
   constraint, a nested class, a member class template, a local class.  Its
   operator() is instantiated later, with the arguments of every template
   around it and the members of the class it is written in. */
template<bool B>struct bc{static constexpr bool v=B;};
struct E0{};
template<class T>concept Big=sizeof(T)>1;

template<class A,class B>constexpr bool same=false;
template<class A>constexpr bool same<A,A> =true;
namespace case1
{
template<class T>struct A{T t{1};int k=[this](auto v){return t+v;}(3);}; int run(){return A<int>{}.k;}
}
namespace case2
{
template<class T>struct B{T t{1};friend int s(const B&b){return [&](auto x){return b.t+x;}(1);}}; int run(){return s(B<int>{});}
}
namespace case3
{
template<class T>struct B{T t{1};friend int s(const B&b){return [&](auto x){return sizeof(T)+x;}(1);}}; int run(){return s(B<int>{});}
}
namespace case4
{
template<class T>struct B{T t{1};friend int s(const B&b){return [&](int x){return sizeof(T)+x;}(1);}}; int run(){return s(B<int>{});}
}
namespace case5
{
template<class T>struct A{static int h(int x){return x+2;}int k=[](auto v){return h(v);}(3);}; int run(){return A<int>{}.k;}
}
namespace case6
{
template<class T>struct A{template<class U>struct M{T t{1};U u{2};int k=[this](auto v){return t+u+v;}(3);};}; int run(){return A<int>::M<char>{}.k;}
}
namespace case7
{
template<class T>struct A{T t{1};int f(int x=[](auto v){return sizeof(T)+v;}(3)){return x;}}; int run(){return A<int>{}.f();}
}
namespace case8
{
template<class T>struct A{static T t;int f(int x=[](auto v){return t+v;}(3)){return x;}};template<class T>T A<T>::t=5; int run(){return A<int>{}.f();}
}
namespace case9
{
template<class T>struct A{void f()noexcept([](auto v){return sizeof(T)+v>4;}(1)){}}; int run(){return noexcept(A<int>{}.f())+2*noexcept(A<char>{}.f());}
}
namespace case10
{
template<class T>struct A{inline static int s=[](auto v){return sizeof(T)+v;}(3);}; int run(){return A<int>::s;}
}
namespace case11
{
template<class T>struct A{static int s;};template<class T>int A<T>::s=[](auto v){return sizeof(T)+v;}(3); int run(){return A<int>::s;}
}
namespace case12
{
template<class T>struct A{static constexpr int c=3;static constexpr int s=[](auto v){return sizeof(T)+c+v;}(3);}; int run(){return A<int>::s;}
}
namespace case13
{
template<class T>struct A{struct N{T t{1};int k=[this](auto v){return t+v;}(3);friend int q(N n){return [&](auto v){return n.t+v+sizeof(T);}(2);}};}; int run(){return A<int>::N{}.k*10+q(A<int>::N{});}
}
namespace case14
{
template<class T>struct A{unsigned b:[](auto v){return sizeof(T)+v;}(1);}; int run(){A<int>a;a.b=31;a.b++;return a.b+7;}
}
namespace case15
{
template<class T>struct A{enum{e=[](auto v){return sizeof(T)+v;}(1)};}; int run(){return A<int>::e;}
}
namespace case16
{
template<class T>struct A{enum E:int{e=[](auto v){return sizeof(T)+v;}(1),f};}; int run(){return A<int>::f;}
}
namespace case17
{
template<class T>struct A{T t{1};operator int(){return [this](auto v){return t+v;}(4);}}; int run(){return A<int>{};}
}
namespace case18
{
template<class T>struct A{T t{1};friend bool operator==(const A&a,const A&b){return [&](auto v){return a.t+v==b.t+v;}(1);}}; int run(){return A<int>{}==A<int>{};}
}
namespace case19
{
template<class T>struct A{T t{1};int k=[this](auto v){return [this,v](auto w){return t+v+w;}(1);}(3);}; int run(){return A<int>{}.k;}
}
namespace case20
{
template<class T>struct A{T t{1};int k=[t=sizeof(T)](auto v){return t+v;}(3);}; int run(){return A<int>{}.k;}
}
namespace case21
{
template<class T>struct A{T t{1};int k=[*this](auto v){return this->t+v;}(3);}; int run(){return A<int>{}.k;}
}
namespace case22
{
template<class T>struct A{T a[2]={[](auto v){return T(v);}(3),[](auto v){return sizeof(T)+v;}(1)};}; int run(){return A<int>{}.a[0]*10+A<int>{}.a[1];}
}
namespace case23
{
template<class T>struct A{alignas([](auto v){return sizeof(T)*v;}(2)) char c;}; int run(){return alignof(A<int>);}
}
namespace case24
{
template<class T>struct A{static_assert([](auto v){return sizeof(T)==v;}(sizeof(T)));int x=3;}; int run(){return A<int>{}.x;}
}
namespace case25
{
template<class T>struct A{template<class U>friend int z(A a,U u){return [&](auto v){return sizeof(T)+sizeof(U)+v+u;}(2);}}; int run(){return z(A<int>{},'\1');}
}
namespace case26
{
template<class T>struct A{template<class U>int f(U u,int d=[](auto v){return sizeof(T)*10+sizeof(U)+v;}(2)){return d;}}; int run(){return A<int>{}.f('a');}
}
namespace case27
{
template<class T>struct A{template<class U>static constexpr int v=[](auto w){return sizeof(T)*10+sizeof(U)+w;}(2);}; int run(){return A<int>::v<char>;}
}
namespace case28
{
template<class T,class...R>struct A{int k=[](auto v){return (sizeof(R)+...)+v;}(3);friend int n(A){return [](auto v){return (sizeof(R)+...)+v;}(4);}}; int run(){return A<int,char,short>{}.k*10+n(A<int,char,short>{});}
}
namespace case29
{
template<class T>struct A{T t{1};int k;A():k([this](auto v){return t+v;}(3)){}}; int run(){return A<int>{}.k;}
}
namespace case30
{
template<class T>struct A{T t{1};int f()requires([](auto v){return sizeof(T)==v;}(4)){return 7;}int f(){return 8;}}; int run(){return A<int>{}.f()*10+A<char>{}.f();}
}
namespace case31
{
template<class T>struct A{T t{1};int k=[](auto v){static int n;return ++n+v;}(0);}; int run(){A<int>{};A<char>{};return A<int>{}.k*10+A<char>{}.k;}
}
namespace case32
{
template<class T>struct P{T p{2};};template<class T>struct A:P<T>{int k=[this](auto v){return this->p+v;}(3);friend int s(A a){return [&](auto v){return a.p+v;}(4);}}; int run(){return A<int>{}.k*10+s(A<int>{});}
}
namespace case33
{
template<class T>struct A{T t{1};struct E{int x;};E e{[this](auto v){return t+v;}(3)};int j=[](auto v)->int{return E{v}.x;}(5);}; int run(){return A<int>{}.e.x*10+A<int>{}.j;}
}
namespace case34
{
template<class T>using X=bc<requires(T t){[](auto a){return a;}(t);}>;template<class U>int g(){return X<U[3]>::v;} int run(){return g<int>();}
}
namespace case35
{
template<class T>using X=bc<requires(T t){[](auto a){return a;}(t);}>;template<class U>int g(){return X<const U[2][3]>::v+2*X<U(*)[3]>::v+4*X<U(U)>::v+8*X<U(&)[2]>::v+16*X<const U*const>::v;} int run(){return g<int>();}
}
namespace case36
{
template<class T>struct A{using F=decltype([](auto v){return sizeof(T)+v;});F f;int k=f(3);}; int run(){return A<int>{}.k;}
}
namespace case37
{
template<class T>struct A{T t{1};int k=[this](int v){return t+v;}(3);friend int s(A a){return [&]{return a.t+(int)sizeof(T);}();}}; int run(){return A<int>{}.k*10+s(A<int>{});}
}
namespace case38
{
template<class T>struct A{static T h(T t){return t+1;}int f(int x=[](auto v){return h(T(v));}(3)){return x;}static int g(int x=[](auto v){return h(T(v));}(5)){return x;}A(int q=[](auto v){return h(T(v));}(1)):q(q){}int q;}; int run(){return A<int>{}.f()*10+A<int>::g()+A<int>{}.q;}
}
namespace case39
{
template<class T>class A{T t{4};public:static int z(const A&a){return a.t;}int f(int x=[](auto v){return A<T>::z(v)+v.t;}(A{})){return x;}template<class U>int g(U u,int x=[](auto v){return v.t+sizeof(U);}(A{})){return x;}}; int run(){return A<int>{}.f()*10+A<int>{}.g('a');}
}
namespace case40
{
template<class T>struct A{T t{1};template<class U>struct M{U u{2};friend int s(M m){return [&](auto v){return m.u+sizeof(T)+v;}(3);}template<class V>friend int w(M m,V){return [&](auto v){return m.u+sizeof(T)+sizeof(V)+v;}(3);}};}; int run(){return s(A<int>::M<char>{})*10+w(A<int>::M<char>{},'a');}
}
namespace case41
{
template<class T>struct A{T t{1};int k=[this](auto...v){return (t+...+v);}(3,4);int j=[&](auto v){auto g=[&](auto w){return t+v+w;};return g(1)+g('\1');}(2);}; int run(){return A<int>{}.k*10+A<int>{}.j;}
}
namespace case42
{
template<class T>struct A{T t{1};friend int s(A a){struct L{T q{3};int g(A&a){return [&](auto v){return a.t+q+v;}(1);}};return L{}.g(a);}int k=[]{struct L{T q{3};};return [](auto v){return L{}.q+v;}(2);}();}; int run(){return s(A<int>{})*10+A<int>{}.k;}
}
namespace case43
{
template<class T>struct A{T t{1};friend auto s(A a){return [a](auto v){return a.t+v;};}auto m(){return [this](auto v){return [this,v](auto w){return t+v+w;};};}}; int run(){A<int>a;return s(a)(4)*10+a.m()(1)(2);}
}
namespace case44
{
template<class T>struct A{T t{1};friend int s(A a){struct L{T q{3};int g(A&a){return [&](auto v){return a.t+q+v;}(1);}};return L{}.g(a);}}; int run(){return s(A<int>{});}
}
namespace case45
{
template<class T>struct A{int k=[]{struct L{T q{3};};return [](auto v){return L{}.q+v;}(2);}();}; int run(){return A<int>{}.k;}
}
namespace case46
{
template<class T>struct A{int k=[]{struct L{T q{3};};return L{}.q;}();}; int run(){return A<int>{}.k;}
}
namespace case47
{
template<class T>struct A{int k=[]{using L=T;return [](auto v){return L(3)+v;}(2);}();}; int run(){return A<int>{}.k;}
}
namespace case48
{
template<class T>int f(){return []{struct L{T q{3};};return [](auto v){return L{}.q+v;}(2);}();}; int run(){return f<int>();}
}
namespace case49
{
template<class T>int f(){struct L{T q{3};int g(){return [&](auto v){return q+v;}(1);}};return L{}.g();} int run(){return f<int>();}
}
int main()
{
    if (case1::run() != 4)
        return 1;
    if (case2::run() != 2)
        return 2;
    if (case3::run() != 5)
        return 3;
    if (case4::run() != 5)
        return 4;
    if (case5::run() != 5)
        return 5;
    if (case6::run() != 6)
        return 6;
    if (case7::run() != 7)
        return 7;
    if (case8::run() != 8)
        return 8;
    if (case9::run() != 1)
        return 9;
    if (case10::run() != 7)
        return 10;
    if (case11::run() != 7)
        return 11;
    if (case12::run() != 10)
        return 12;
    if (case13::run() != 47)
        return 13;
    if (case14::run() != 7)
        return 14;
    if (case15::run() != 5)
        return 15;
    if (case16::run() != 6)
        return 16;
    if (case17::run() != 5)
        return 17;
    if (case18::run() != 1)
        return 18;
    if (case19::run() != 5)
        return 19;
    if (case20::run() != 7)
        return 20;
    if (case21::run() != 4)
        return 21;
    if (case22::run() != 35)
        return 22;
    if (case23::run() != 8)
        return 23;
    if (case24::run() != 3)
        return 24;
    if (case25::run() != 8)
        return 25;
    if (case26::run() != 43)
        return 26;
    if (case27::run() != 43)
        return 27;
    if (case28::run() != 67)
        return 28;
    if (case29::run() != 4)
        return 29;
    if (case30::run() != 78)
        return 30;
    if (case31::run() != 22)
        return 31;
    if (case32::run() != 56)
        return 32;
    if (case33::run() != 45)
        return 33;
    if (case34::run() != 1)
        return 34;
    if (case35::run() != 31)
        return 35;
    if (case36::run() != 7)
        return 36;
    if (case37::run() != 45)
        return 37;
    if (case38::run() != 48)
        return 38;
    if (case39::run() != 85)
        return 39;
    if (case40::run() != 100)
        return 40;
    if (case41::run() != 88)
        return 41;
    if (case42::run() != 55)
        return 42;
    if (case43::run() != 54)
        return 43;
    if (case44::run() != 5)
        return 44;
    if (case45::run() != 5)
        return 45;
    if (case46::run() != 3)
        return 46;
    if (case47::run() != 5)
        return 47;
    if (case48::run() != 5)
        return 48;
    if (case49::run() != 4)
        return 49;
}

/* cxx-run-flags: -std=c++20 -fsema2 */
/* [temp.static], [temp.inst]/3: a template's static data member or variable
   template defined after its use, whose definition gives the array's bound,
   that is explicitly specialized, or whose default constructor its definition
   calls: that uses the destructor of a class not complete at the member's
   declaration, and runs for each element of an array */
namespace case1
{
template<class T,int N>struct X{static T a[];};template<class T,int N>T X<T,N>::a[N]={1,2};
int run(){return sizeof(X<int,3>::a)+X<int,3>::a[1];}
}
namespace case2
{
template<class T,int N>struct X{static T a[];};int*p=X<int,3>::a;template<class T,int N>T X<T,N>::a[N]={1,2};
int run(){return sizeof(X<int,3>::a)+p[1];}
}
namespace case3
{
template<class T>struct X{static T a[];};template<class T>T X<T>::a[]={1,2,3};
int run(){return sizeof(X<int>::a)+X<int>::a[1];}
}
namespace case4
{
template<class T>struct X{static T a[];};template<class T>T X<T>::a[2]={1,2};
int run(){return sizeof(X<int>::a)+X<int>::a[1];}
}
namespace case5
{
template<class T>struct A{template<class U>static T x[];};template<class T>template<class U>T A<T>::x[sizeof(U)+2]={7,8};
int run(){return sizeof(A<int>::x<char>)+A<int>::x<char>[1];}
}
namespace case6
{
template<class T>struct A{template<class U>static T x[];};int*e=A<int>::x<char>;template<class T>template<class U>T A<T>::x[sizeof(U)+2]={7,8};
int run(){return sizeof(A<int>::x<char>)+e[1];}
}
namespace case7
{
struct A{template<class U>static U x[];};template<class U>U A::x[]={7,8,9};
int run(){return sizeof(A::x<int>)+A::x<char>[1];}
}
namespace case8
{
struct A{template<class U>static U x[];};template<class U>U A::x[4]={7,8,9};
int run(){return sizeof(A::x<int>)+A::x<char>[1];}
}
namespace case9
{
template<class T>extern T v[];template<class T>T v[]={1,2,3};
int run(){return sizeof(v<int>)+v<long>[2];}
}
namespace case10
{
template<class T>extern T v[];template<class T>T v[4]={1,2,3};
int run(){return sizeof(v<int>)+v<long>[2];}
}
namespace case11
{
template<class T>extern T v[];template<class T>T v[sizeof(T)]={1,2,3};
int run(){return sizeof(v<int>)+v<long>[2];}
}
namespace case12
{
template<class T>extern T v[];long*p=v<long>;template<class T>T v[]={1,2,3};
int run(){return sizeof(v<int>)+p[2];}
}
namespace case13
{
template<class T,int N>struct X{static T a[N];};template<class T,int N>T X<T,N>::a[]={1,2};
int run(){return sizeof(X<int,3>::a);}
}
namespace case14
{
template<class T,int N>struct X{static T a[][N];};template<class T,int N>T X<T,N>::a[][N]={{1,2},{3}};
int run(){return sizeof(X<int,3>::a);}
}
namespace case15
{
template<class T>struct X{static inline int b;static int c;static const int d;};template<>int X<int>::b=20;template<>inline int X<int>::c=30;template<class T>constexpr int X<T>::d=40;
int run(){return X<int>::b+X<int>::c+X<int>::d;}
}
namespace case16
{
template<class T=void>struct A{A(){}A(int i):k(i){}~A(){}int k=1;static A instance;};template<class T>A<T>A<T>::instance;template A<>A<>::instance;template<>A<int>A<int>::instance=A<int>(4);
int run(){return A<int>::instance.k+A<>::instance.k;}
}
namespace case17
{
template<class T>struct S{static inline T v=1;};template<>int S<int>::v=2;template<>inline long S<long>::v=3;
int run(){return S<int>::v+S<long>::v;}
}
namespace case18
{
template<class T>struct S{static T v;};template<class T>T S<T>::v=1;template<>int S<int>::v=2;template<>char S<char>::v;extern template long S<long>::v;
int run(){return S<int>::v;}
}
namespace case19
{
template<class T>struct S{static constexpr int k=3;};template<>constexpr int S<int>::k=4;
int run(){char a[S<int>::k];return sizeof(a)+S<long>::k;}
}
namespace case20
{
template<class T>struct X{static T a[];};int*p=X<int>::a;template<class T>T X<T>::a[]={1,2,3};
int run(){return sizeof(X<int>::a)+p[1];}
}
namespace case21
{
template<class T>constexpr T v[]={1,2,3};
int run(){int s=sizeof(v<int>)+v<char>[1]+sizeof(v<char>);for(auto e:v<long>)s+=e;static_assert(v<int>[2]==3);return s;}
}
namespace case22
{
template<class T>struct Q{template<class U>static constexpr T t[]={T(1),T(2),T(sizeof(U))};};template<class T>template<class U>constexpr T Q<T>::t[];
int run(){return Q<int>::t<char>[2]+sizeof(Q<char>::t<int>);}
}
namespace case23
{
struct P{const char*n;int v;};template<class E>extern const P names[];enum C{r,g};template<>const P names<C>[]={{"r",0},{"g",1}};template<class E>int count(){int c=0;for(auto&x:names<E>)c+=x.v+1;return c;}
int run(){return count<C>();}
}
namespace case24
{
template<class T>struct Q{template<class U>static constexpr T t=sizeof(U);};template<class T>template<class U>constexpr T Q<T>::t;
int run(){return Q<int>::t<char>+*&Q<char>::t<int>;}
}
namespace case25
{
struct Q{template<class U>static constexpr int t=sizeof(U);};template<class U>constexpr int Q::t;
int run(){return Q::t<char>+*&Q::t<int>;}
}
namespace case26
{
struct Q{template<class U>static const int t=sizeof(U);};template<class U>const int Q::t;
int run(){return Q::t<char>+*&Q::t<int>;}
}
namespace case27
{
template<class T>struct A{A(){}~A(){}static A i;};template<class T>A<T>A<T>::i;template A<int>A<int>::i;
int run(){return 0;}
}
namespace case28
{
template<class T>struct A{A(){}~A(){}static A i;};template<class T>A<T>A<T>::i;
int run(){return &A<int>::i==0;}
}
namespace case29
{
template<class T>struct A{A(){}~A(){}static A i;};template<class T>A<T>A<T>::i;template struct A<int>;
int run(){return 0;}
}
namespace case30
{
template<class T>struct D{~D(){}};template<class T>struct A{static D<T> i;};template<class T>D<T>A<T>::i;template D<int>A<int>::i;
int run(){return 0;}
}
namespace case31
{
template<class T>struct D{~D(){}};template<class T>struct A{static D<T> i[2];};template<class T>D<T>A<T>::i[2];template D<int>A<int>::i[2];
int run(){return 0;}
}
namespace case32
{
template<class T>struct D{~D(){}};template<class T>D<T>i;template D<int>i<int>;
int run(){return 0;}
}
namespace case33
{
template<class T>struct D{D(){}~D(){}};template<class T>D<T>i[2];template D<int>i<int>[2];
int run(){return 0;}
}
namespace case34
{
template<class T>struct D{~D(){}};D<int>g[2];static D<char>h;
int run(){static D<long>k;return 0;}
}
namespace case35
{
int n;template<class T>struct D{int v=0;D(){v=++n;}~D(){}};template<class T>struct A{static D<T> i[3];};template<class T>D<T>A<T>::i[3];
int run(){return A<int>::i[0].v*100+A<int>::i[2].v+n;}
}
namespace case36
{
int n;template<class T>struct D{int v=0;D(){v=++n;}~D(){}};template<class T>D<T>i[3];
int run(){return i<int>[0].v*100+i<int>[2].v+n;}
}
namespace case37
{
int n;template<class T>struct D{int v=0;D(){v=++n;}~D(){}};template<class T>struct A{static D<T> i[2][2];static inline D<T> j[2];};template<class T>D<T>A<T>::i[2][2];
/* (which array comes first is unordered, [basic.start.dynamic]/1) */
int run(){return n*10+(A<int>::i[1][1].v!=0&&A<int>::j[1].v!=0);}
}
namespace case38
{
template<class T>struct D{int v=7;};template<class T>struct A{static D<T> i[3];};template<class T>D<T>A<T>::i[3];
int run(){return A<int>::i[0].v+A<int>::i[2].v;}
}
namespace case39
{
template<class T>struct D{int v=7;};template<class T>D<T>i[3];template<class T>struct A{static inline D<T> i[3];};
int run(){return i<int>[2].v+A<int>::i[1].v;}
}
namespace case40
{
template<class T>struct A{A(){}~A(){}};template<class T>struct B{static A<T> i;};template<class T>A<T>B<T>::i;
int run(){return &B<int>::i==0;}
}
namespace case41
{
struct Q{Q(){}};template<class T>struct A:Q{~A(){}static A i;};template<class T>A<T>A<T>::i;
int run(){return &A<int>::i==0;}
}
namespace case42
{
template<class T>struct A{A(int){}~A(){}static A i;};template<class T>A<T>A<T>::i(3);
int run(){return &A<int>::i==0;}
}
namespace case43
{
template<class T>struct A{A(int){}~A(){}static A i;};template<class T>A<T>A<T>::i=A<T>(3);
int run(){return &A<int>::i==0;}
}
namespace case44
{
template<class T>struct A{A(int){}~A(){}static A i;};template<class T>A<T>A<T>::i{3};
int run(){return &A<int>::i==0;}
}
namespace case45
{
template<class T>struct A{A(){}~A(){}static A&g(){static A i;return i;}};
int run(){return &A<int>::g()==0;}
}
namespace case46
{
template<class T>struct A{A(){}~A(){}static A i[2];};template<class T>A<T>A<T>::i[2];
int run(){return &A<int>::i[1]==0;}
}
namespace case47
{
template<class T>struct S{static T&g(){return i;}static T i;S(){}~S(){}};template<class T>T S<T>::i;struct M:S<M>{int k=3;};
int run(){return M::g().k;}
}
namespace case48
{
template<class T>struct A{A(){}~A(){}static A i;static A*p;};template<class T>A<T>A<T>::i;template<class T>A<T>*A<T>::p=new A<T>;
int run(){return A<int>::p==0;}
}
int main()
{
    if (case1::run() != 14)
        return 1;
    if (case2::run() != 14)
        return 2;
    if (case3::run() != 14)
        return 3;
    if (case4::run() != 10)
        return 4;
    if (case5::run() != 20)
        return 5;
    if (case6::run() != 20)
        return 6;
    if (case7::run() != 20)
        return 7;
    if (case8::run() != 24)
        return 8;
    if (case9::run() != 15)
        return 9;
    if (case10::run() != 19)
        return 10;
    if (case11::run() != 19)
        return 11;
    if (case12::run() != 15)
        return 12;
    if (case13::run() != 12)
        return 13;
    if (case14::run() != 24)
        return 14;
    if (case15::run() != 90)
        return 15;
    if (case16::run() != 5)
        return 16;
    if (case17::run() != 5)
        return 17;
    if (case18::run() != 2)
        return 18;
    if (case19::run() != 7)
        return 19;
    if (case20::run() != 14)
        return 20;
    if (case21::run() != 23)
        return 21;
    if (case22::run() != 4)
        return 22;
    if (case23::run() != 3)
        return 23;
    if (case24::run() != 5)
        return 24;
    if (case25::run() != 5)
        return 25;
    if (case26::run() != 5)
        return 26;
    if (case27::run() != 0)
        return 27;
    if (case28::run() != 0)
        return 28;
    if (case29::run() != 0)
        return 29;
    if (case30::run() != 0)
        return 30;
    if (case31::run() != 0)
        return 31;
    if (case32::run() != 0)
        return 32;
    if (case33::run() != 0)
        return 33;
    if (case34::run() != 0)
        return 34;
    if (case35::run() != 106)
        return 35;
    if (case36::run() != 106)
        return 36;
    if (case37::run() != 61)
        return 37;
    if (case38::run() != 14)
        return 38;
    if (case39::run() != 14)
        return 39;
    if (case40::run() != 0)
        return 40;
    if (case41::run() != 0)
        return 41;
    if (case42::run() != 0)
        return 42;
    if (case43::run() != 0)
        return 43;
    if (case44::run() != 0)
        return 44;
    if (case45::run() != 0)
        return 45;
    if (case46::run() != 0)
        return 46;
    if (case47::run() != 3)
        return 47;
    if (case48::run() != 0)
        return 48;
}

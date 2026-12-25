/* cxx-run-flags: -std=c++20 -fsema2 */
/* [temp.expl.spec]/16, [temp.mem]/1: the members of a member template that is
   explicitly specialized for one class, defined outside it: `template<>` and the
   template's own head */
namespace case1
{
template<class T>struct W{};template<>struct W<int>{template<class U>struct D;};template<class U>struct W<int>::D{int f();};template<class U>int W<int>::D<U>::f(){return 3;}
int run(){return W<int>::D<char>{}.f();}
}
namespace case2
{
template<class T>struct W{template<class U>struct D{int f(){return 1;}};};template<>template<class U>struct W<int>::D{int f();static int s;};template<>template<class U>int W<int>::D<U>::f(){return 3;}template<>template<class U>int W<int>::D<U>::s=4;
int run(){return W<int>::D<char>{}.f()*10+W<int>::D<char>::s+W<char>::D<int>{}.f();}
}
namespace case3
{
template<class T>struct W{template<class U>struct D{};};template<>template<class U>struct W<int>::D{int f();D();~D();struct N;template<class V>int g(V);};template<>template<class U>struct W<int>::D<U>::N{int k=7;};template<>template<class U>W<int>::D<U>::D(){}template<>template<class U>W<int>::D<U>::~D(){}template<>template<class U>template<class V>int W<int>::D<U>::g(V){return sizeof(U)+sizeof(V);}
int run(){W<int>::D<char>d;return d.g(1)+W<int>::D<int>::N{}.k;}
}
namespace case4
{
template<class T>struct W{template<class U>struct D{int f(){return 1;}};};template<>template<class U>struct W<int>::D{int f();};template<>template<>int W<int>::D<char>::f(){return 5;}template<>template<class U>int W<int>::D<U>::f(){return 2;}
int run(){return W<int>::D<char>{}.f()*10+W<int>::D<int>{}.f();}
}
namespace case5
{
template<class T>struct W{template<class U>int f(U){return 1;}template<class U>static constexpr int v=1;};template<>template<class U>int W<int>::f(U){return 2;}template<>template<class U>constexpr int W<int>::v=6;
int run(){return W<int>{}.f(1)*10+W<int>::v<char>+W<char>{}.f(1);}
}
namespace case6
{
template<class T>struct W{template<class U>struct D;};template<>template<class U>struct W<int>::D{enum class E:int;friend int h(D){return 8;}int f();};template<>template<class U>inline int W<int>::D<U>::f(){return h(*this);}
int run(){return W<int>::D<char>{}.f();}
}
namespace case7
{
template<class T>struct W{};template<>struct W<int>{template<class U>struct D{struct N;template<class V>struct M;};};template<class U>struct W<int>::D<U>::N{int f();};template<class U>int W<int>::D<U>::N::f(){return 3;}template<class U>template<class V>struct W<int>::D<U>::M{int g();};template<class U>template<class V>int W<int>::D<U>::M<V>::g(){return sizeof(V);}
int run(){return W<int>::D<char>::N{}.f()*10+W<int>::D<int>::M<long long>{}.g();}
}
namespace case8
{
template<class T>struct W{template<class U>struct D;};template<>template<class U>struct W<int>::D{struct N;template<class V>struct M;};template<>template<class U>struct W<int>::D<U>::N{int f();};template<>template<class U>int W<int>::D<U>::N::f(){return 3;}template<>template<class U>template<class V>struct W<int>::D<U>::M{int g();};template<>template<class U>template<class V>int W<int>::D<U>::M<V>::g(){return sizeof(V);}
int run(){return W<int>::D<char>::N{}.f()*10+W<int>::D<int>::M<long long>{}.g();}
}
int main()
{
    if (case1::run() != 3)
        return 1;
    if (case2::run() != 35)
        return 2;
    if (case3::run() != 12)
        return 3;
    if (case4::run() != 52)
        return 4;
    if (case5::run() != 27)
        return 5;
    if (case6::run() != 8)
        return 6;
    if (case7::run() != 38)
        return 7;
    if (case8::run() != 38)
        return 8;
}

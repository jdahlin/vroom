/* cxx-run-flags: -std=c++20 */
/* [temp.names]/3: the first > of a >> ends a template-argument-list, the
   second is the operator: vm<int>>1 is vm<int> > 1, no shift */
namespace case1
{
template<class T>int vm=701;int f(){return vm<int>>1;}
int run(){return f();}
}
namespace case2
{
template<class T>constexpr int vm=701;constexpr int f(){return vm<int>>1;}static_assert(f()==1);int a[vm<int>>1];
int run(){return sizeof a;}
}
namespace case3
{
template<class T>struct V{};template<class T>constexpr int vm=9;
int run(){return (vm<V<int>>>1)*2+(vm<V<int>>>=9);}
}
namespace case4
{
template<class T>struct V{};template<class T>constexpr int vm=9;
int run(){return (vm<V<int>>>=9)*2+(vm<V<int>>>>2);}
}
namespace case5
{
template<class T>constexpr int vm=9;
int run(){return (vm<int> >>1)*10+(vm<int>>1)+(vm<int>+1>>1);}
}
namespace case6
{
struct B{int v;bool operator>(int o)const{return v>o;}int operator>>(int)const{return 40;}};template<class T>B vm{5};
int run(){return (vm<int>>4)*2+(vm<int>>6);}
}
namespace case7
{
template<class T>constexpr int vm=9;template<int>struct I{static int v(){return 1;}};template<>struct I<1>{static int v(){return 6;}};
int run(){return I<(vm<int>>8)>::v();}
}
namespace case8
{
template<class T>constexpr int vm=1;
int run(){if constexpr(vm<int>>0)return 4;else return 5;}
}
namespace case9
{
template<class T>constexpr bool ok=true;template<class T>requires(ok<T>>0)int q(T){return 3;}
int run(){return q(1);}
}
namespace case10
{
template<class T>constexpr int vm=9;enum E{a=vm<int>>1,b=vm<int> >>1};struct S{int f:(vm<int>>1)+3;};
int run(){return a*10+b;}
}
int main()
{
    if (case1::run() != 1)
        return 1;
    if (case2::run() != 4)
        return 2;
    if (case3::run() != 3)
        return 3;
    if (case4::run() != 4)
        return 4;
    if (case5::run() != 46)
        return 5;
    if (case6::run() != 2)
        return 6;
    if (case7::run() != 6)
        return 7;
    if (case8::run() != 4)
        return 8;
    if (case9::run() != 3)
        return 9;
    if (case10::run() != 14)
        return 10;
}

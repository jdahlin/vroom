/* cxx-run-flags: -std=c++20 -fsema2 */
/* [temp.deduct.type]/13: the template parameters in the declared type of a
   parameter `auto (*P)(U)` are deduced from the type of its value;
   [temp.class.order]: `auto (*)(int)` is more specialized than `auto (*)(U)` */
namespace case1
{
template<class T>struct A{template<auto X>struct B{static int v(){return 0;}};template<class U,auto(*P)(T,U)>struct B<P>{static int v(){return sizeof(U);}};};void g(int,long long){}
int run(){return A<int>::B<&g>::v();}
}
namespace case2
{
template<auto X>struct B{static int v(){return 0;}};template<class U,auto(*P)(int,U)>struct B<P>{static int v(){return sizeof(U);}};void g(int,long long){}
int run(){return B<&g>::v();}
}
namespace case3
{
template<auto X>struct B{static int v(){return 0;}};template<class U,U*P>struct B<P>{static int v(){return sizeof(U);}};long long g;
int run(){return B<&g>::v();}
}
namespace case4
{
template<auto X>struct B{static int v(){return 0;}};template<class R,class U,R(*P)(U)>struct B<P>{static int v(){return sizeof(U)+sizeof(R);}};int g(long long){return 0;}
int run(){return B<&g>::v();}
}
namespace case5
{
template<auto X>struct B{static int v(){return 0;}};template<class R,class...U,R(*P)(U...)>struct B<P>{static int v(){return sizeof...(U)+sizeof(R);}};int g(long long,int){return 0;}
int run(){return B<&g>::v();}
}
namespace case6
{
template<auto X>struct B{static int v(){return 0;}};template<class C,class U,U C::*P>struct B<P>{static int v(){return sizeof(U)+sizeof(C);}};struct S{char c;int m;};
int run(){return B<&S::m>::v();}
}
namespace case7
{
template<auto X>struct B{static int v(){return 0;}};template<class C,auto C::*P>struct B<P>{static int v(){return sizeof(C);}};struct S{char c;int m;void f();};
int run(){return B<&S::m>::v();}
}
namespace case8
{
template<auto X>struct B{static int v(){return 0;}};template<auto*P>struct B<P>{static int v(){return 1;}};template<class U,auto(*P)(U)>struct B<P>{static int v(){return 2;}};template<auto(*P)(int)>struct B<P>{static int v(){return 3;}};void f(int){}void g(char){}int h;
int run(){return B<&f>::v()*36+B<&g>::v()*6+B<&h>::v();}
}
namespace case9
{
template<auto X>struct B{static int v(){return 0;}};template<class U,auto(*P)(U,U)>struct B<P>{static int v(){return 1;}};void f(int,int){}void g(char,int){}
int run(){return B<&f>::v()*10+B<&g>::v();}
}
int main()
{
    if (case1::run() != 8)
        return 1;
    if (case2::run() != 8)
        return 2;
    if (case3::run() != 8)
        return 3;
    if (case4::run() != 12)
        return 4;
    if (case5::run() != 6)
        return 5;
    if (case6::run() != 12)
        return 6;
    if (case7::run() != 8)
        return 7;
    if (case8::run() != 121)
        return 8;
    if (case9::run() != 10)
        return 9;
}

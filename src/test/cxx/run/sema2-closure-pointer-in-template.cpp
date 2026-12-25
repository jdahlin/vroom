/* cxx-run-flags: -std=c++20 -fsema2 */
/* [expr.prim.lambda.closure]/7: a closure type that is no templated entity's
   has its conversion to a pointer to function in a template too: a default
   argument of a specialization called with known arguments, a namespace-scope
   lambda passed, dereferenced or a template argument */
namespace case1
{
template<class T,class F=int(*)()>int un(T t,F f=[]{return 5;}){return f();}
template<class T>int g(T t){return un(1);} 
int run(){return g(1);}
}
namespace case2
{
template<class T,class F=int(*)()>int un(T t,F f=[]{return 5;}){return f();}
template<class T>int g(T t){return un(t);} 
int run(){return g(1);}
}
namespace case3
{
template<class T,class F=int(*)(int)>int un(T t,F f=[](auto x){return x+(int)sizeof(T);}){return f(1);}
template<class T>int g(T t){return un(1);} 
int run(){return g(1);}
}
namespace case4
{
template<class T>int un(T t,int(*f)()=[]{return 5;}){return f();}
template<class T>int g(T t){return un(1);} 
int run(){return g(1);}
}
namespace case5
{
template<class T>struct S{static int un(T t,int(*f)()=[]{return 5;}){return f();}};
template<class T>int g(T t){return S<int>::un(1);} 
int run(){return g(1);}
}
namespace case6
{
int un(int t,int(*f)()=[]{return 5;}){return f();}
template<class T>int g(T t){return un(1);} 
int run(){return g(1);}
}
namespace case7
{
struct W{int v;template<class F>W(F f):v(f()){}};template<class T>int un(T t,W w=[]{return 5;}){return w.v;}
template<class T>int g(T t){return un(1);} 
int run(){return g(1);}
}
namespace case8
{
template<class T,class F=int(*)()>int un(T t,F f=+[]{return 5;}){return f();}
template<class T>int g(T t){return un(1);} 
int run(){return g(1);}
}
namespace case9
{
auto gl=[](int x){return x+2;};auto gg=[](auto x){return x+3;};template<class T>int g(T t){int(*p)(int)=gl;int(*q)(int)=gg;return p(1)+q(1)+(+gl)(t)+(*gl)(1);} 
int run(){return g(1);}
}
namespace case10
{
auto gl=[](int x){return x+2;};int ap(int(*f)(int)){return f(1);}template<class T>struct S{int m=ap(gl);int h(){return ap(gl)+ap([](int x){return x;})+ap([](auto x){return x+(int)sizeof(T);});}};
int run(){return S<int>{}.m*10+S<int>{}.h();}
}
namespace case11
{
inline auto gl=[]{return 3;};template<int(*F)()>int c(){return F();}template<class T>int g(){return c<gl>()+c<+gl>();}
int run(){return g<int>();}
}
namespace case12
{
inline auto gl=[]{return 3;};template<int(*F)()>int c(){return F();}
int run(){return c<gl>()+c<+gl>();}
}
namespace case13
{
inline auto gl=[]{return 3;};template<int(*F)()>int c(){return F();}template<class T>int g(){return c<gl>();}
int run(){return g<int>();}
}
namespace case14
{
inline auto gl=[]{return 3;};template<int(*F)()>int c(){return F();}template<class T>int g(){return c<+gl>();}
int run(){return g<int>();}
}
namespace case15
{
inline constexpr auto gl=[]{return 3;};template<int(*F)()>int c(){return F();}template<class T>int g(){return c<gl>()+c<+gl>();}
int run(){return g<int>();}
}
int main()
{
    if (case1::run() != 5)
        return 1;
    if (case2::run() != 5)
        return 2;
    if (case3::run() != 5)
        return 3;
    if (case4::run() != 5)
        return 4;
    if (case5::run() != 5)
        return 5;
    if (case6::run() != 5)
        return 6;
    if (case7::run() != 5)
        return 7;
    if (case8::run() != 5)
        return 8;
    if (case9::run() != 13)
        return 9;
    if (case10::run() != 39)
        return 10;
    if (case11::run() != 6)
        return 11;
    if (case12::run() != 6)
        return 12;
    if (case13::run() != 3)
        return 13;
    if (case14::run() != 3)
        return 14;
    if (case15::run() != 6)
        return 15;
}

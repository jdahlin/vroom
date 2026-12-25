/* cxx-run-flags: -std=c++20 -fsema2 */
/* [over.ics.rank]/4.3, /4.4: of the results of two conversion functions the
   better is the one whose second standard conversion is: a pointer to the
   nearer base class, a reference to it, a member pointer's nearer derived one */
namespace case1
{
struct A{int a;};struct B:A{};struct C:B{};typedef int A::*pa;typedef int B::*pb;typedef int C::*pc;struct X{operator pa(){return 0;}operator pb(){k=2;return 0;}static int k;};int X::k;int g(pc){return X::k;}
int run(){X x;return g(x);}
}
namespace case2
{
struct A{};struct B:A{};struct C:B{};struct X{operator B*(){k=1;return 0;}operator C*(){k=2;return 0;}static int k;};int X::k;int g(A*){return X::k;}
int run(){X x;return g(x);}
}
namespace case3
{
struct A{};struct B:A{};struct C:B{};struct X{B b;C c;operator B&(){k=1;return b;}operator C&(){k=2;return c;}static int k;};int X::k;int g(const A&){return X::k;}
int run(){X x;return g(x);}
}
namespace case4
{
struct A{A(){}A(const A&){}};struct B:A{};struct C:B{};struct X{B b;C c;operator B&(){k=1;return b;}operator C&(){k=2;return c;}static int k;};int X::k;int g(A){return X::k;}
int run(){X x;return g(x);}
}
namespace case5
{
struct A{A(){}A(const A&){}};struct B:A{};struct C:B{};struct X{B b;C c;operator B(){k=1;return b;}operator C(){k=2;return c;}static int k;};int X::k;int g(A){return X::k;}
int run(){X x;return g(x);}
}
namespace case6
{
struct X{operator int(){return 1;}operator long(){return 2;}};int g(long a){return a;}
int run(){X x;return g(x);}
}
namespace case7
{
struct A{A(const char*){}A(A&&)=delete;};
int run(){A a("OK");A b{"x"};A c=A("y");return 0;}
}
namespace case8
{
struct A{A(const char*){}A(A&&)=delete;};
int run(){A a("OK"+1);const char*p="k";A b(p);A*q=new A(p);return 0;}
}
int main()
{
    if (case1::run() != 2)
        return 1;
    if (case2::run() != 1)
        return 2;
    if (case3::run() != 1)
        return 3;
    if (case4::run() != 1)
        return 4;
    if (case5::run() != 1)
        return 5;
    if (case6::run() != 2)
        return 6;
    if (case7::run() != 0)
        return 7;
    if (case8::run() != 0)
        return 8;
}

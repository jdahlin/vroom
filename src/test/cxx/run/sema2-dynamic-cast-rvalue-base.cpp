/* cxx-run-flags: -std=c++20 -fsema2 */
/* [expr.dynamic.cast]/2, /5: dynamic_cast to an rvalue reference to the same
   class or a base class: a prvalue's temporary lives as long as the reference
   it is bound to ([class.temporary]/6) */
namespace case1
{
struct B{int v=1;virtual ~B(){}};struct D:B{int w=2;};
int run(){B&&b=dynamic_cast<B&&>(D{});return b.v+1;}
}
namespace case2
{
struct B{int v=1;virtual ~B(){}};struct D:B{int w=2;};D g(){return D{};}
int run(){return dynamic_cast<const B&&>(g()).v+2;}
}
namespace case3
{
int n=0;struct B{int v=1;virtual ~B(){n+=5;}};struct D:B{int w=2;};int h(){B&&b=dynamic_cast<B&&>(D{});return n+b.v;}
int run(){return h()*10+n;}
}
namespace case4
{
struct B{int v=1;virtual ~B(){}};struct D:B{int w=2;};
int run(){D&&b=dynamic_cast<D&&>(D{});return b.w+1;}
}
namespace case5
{
struct B{int v=1;virtual ~B(){}};struct D:B{int w=2;};
int run(){D d;B&b=d;return dynamic_cast<D&&>(static_cast<B&&>(b)).w+1;}
}
namespace case6
{
struct B{int v=1;virtual ~B(){}};struct D:B{int w=2;};
int run(){D d;B&&b=dynamic_cast<B&&>(d);b.v=5;return d.v;}
}
namespace case7
{
struct X{int x=9;};struct B{int v=1;};struct D:X,B{int w=2;};
int run(){D d;const B&&b=dynamic_cast<const B&&>(static_cast<D&&>(d));return b.v+3;}
}
namespace case8
{
struct B{int v=1;virtual ~B(){}};struct D:virtual B{int w=2;};template<class T>int f(){return dynamic_cast<T&&>(D{}).v+4;}
int run(){return f<B>()+f<D>();}
}
int main()
{
    if (case1::run() != 2)
        return 1;
    if (case2::run() != 3)
        return 2;
    if (case3::run() != 15)
        return 3;
    if (case4::run() != 3)
        return 4;
    if (case5::run() != 3)
        return 5;
    if (case6::run() != 5)
        return 6;
    if (case7::run() != 4)
        return 7;
    if (case8::run() != 10)
        return 8;
}

/* cxx-run-flags: -std=c++20 -fsema2 */
/* [ext:weak_import]: a declaration's symbol is weak and may be null, a
   definition's is not */
namespace case1
{
__attribute__((weak_import)) int f(){return 1;}
int run(){return f();}
}
namespace case2
{
__attribute__((weak_import)) int f();
int run(){return f?1:2;}
}
namespace case3
{
__attribute__((weak_import)) extern int v;
int run(){return &v?1:2;}
}
namespace case4
{
__attribute__((weak_import)) int f();int f(){return 3;}
int run(){return f();}
}
namespace case5
{
int f();__attribute__((weak_import)) int f();
int run(){return f?1:2;}
}
namespace case6
{
int f(){return 1;}__attribute__((weak_import)) int f();
int run(){return f();}
}
namespace case7
{
__attribute__((weak_import)) int v=3;
int run(){return v;}
}
namespace case8
{
struct S{__attribute__((weak_import)) void f();__attribute__((weak_import)) static int s;};
int run(){return &S::s?1:2;}
}
namespace case9
{
__attribute__((weak_import)) static int f();
int run(){return 0;}
}
int main()
{
    if (case1::run() != 1)
        return 1;
    if (case2::run() != 2)
        return 2;
    if (case3::run() != 2)
        return 3;
    if (case4::run() != 3)
        return 4;
    if (case5::run() != 2)
        return 5;
    if (case6::run() != 1)
        return 6;
    if (case7::run() != 3)
        return 7;
    if (case8::run() != 2)
        return 8;
    if (case9::run() != 0)
        return 9;
}

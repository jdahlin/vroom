/* cxx-run-flags: -std=c++20 -fsema2 */
/* sema2: [abi:mangle.name] the symbols of namespace members: nested names,
   an inline namespace spelled out, ::std as St, a variable of a namespace
   mangled ([abi:mangling-structure] exempts the global namespace's alone) */
namespace N {
int x = 1;
int f()
{
    return 1;
}
namespace M {
int g()
{
    return 2;
}
int y;
}
inline namespace I {
int h()
{
    return 3;
}
}
}
namespace std {
int s()
{
    return 4;
}
int v;
namespace N {
int t()
{
    return 5;
}
}
}
namespace A::B::C {
int u;
}
int main()
{
    return 0;
}

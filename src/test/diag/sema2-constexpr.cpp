/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [dcl.constexpr]: constexpr and consteval functions and variables */
constexpr int c = 3;
constexpr int f();
constexpr int f()
{
    return 1;
}
consteval int g()
{
    return 2;
}
struct S {
    constexpr int m()
    {
        return 4;
    }
    consteval void n();
};
template <class T> constexpr int v = 5;
template <class T> constexpr int t()
{
    return 6;
}
namespace N {
constexpr int c = 7;
}
int main()
{
    return 0;
}

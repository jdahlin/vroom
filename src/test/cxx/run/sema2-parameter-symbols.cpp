/* cxx-run-flags: -std=c++20 -fsema2 */
/* sema2: [abi:mangle.function-type] the parameter types of a function's
   symbol: builtin types, the ellipsis, class types and the substitutions
   of their names and prefixes ([abi:mangling-compression]) */
struct S {
};
namespace N {
struct T {
};
int f(T, T, S)
{
    return 1;
}
int g(T, ...)
{
    return 2;
}
void k(S, T, S, T)
{
}
}
namespace std {
struct V {
};
int h(V, V)
{
    return 3;
}
}
int f(int, char, unsigned long, double, bool)
{
    return 4;
}
int main()
{
    return 0;
}

/* [meta.const.eval]/1: __builtin_is_constant_evaluated() in an if condition
   evaluated at run time is false (the condition is not manifestly
   constant-evaluated, [expr.const]/14), though the front end folds the
   condition as clang does */
int a(int n)
{
    if (__builtin_is_constant_evaluated())
        return 1;
    return 2;
}
constexpr int b(int n)
{
    if (__builtin_is_constant_evaluated())
        return 1;
    return 2;
}
constexpr bool ice()
{
    return __builtin_is_constant_evaluated();
}
constexpr int c(int n)
{
    if (ice())
        return 1;
    return 2;
}
static_assert(b(0) == 1);
int main(int argc, char **)
{
    int r = a(argc) + b(argc) + c(argc);
    return r - 6;
}

/* cxx-run-flags: -std=c++23 -fsema2 */
/* P2564R3: the constant initializer of a variable is an immediate function
   context: the address of an immediate function may be taken in it */
consteval int one()
{
    return 1;
}
template <class F> constexpr int call(F f)
{
    return f();
}
constexpr int a = call(one);
constinit int b = call(&one);
int c = call(one);
int d[2] = {call(one), 2};
int &&e = call(one);
template <class T> constexpr int g = call(one);
int in_function()
{
    constexpr int x = call(one);
    static int y = call(one);
    const int z = call(one);
    return x + y + z;
}
int main()
{
    if (a + b + c + d[0] + e + g<int> != 6)
        return 1;
    if (in_function() != 3)
        return 2;
    return 0;
}

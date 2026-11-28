/* [dcl.attr.assume] (C++23, clang's extension): [[assume(expr)]] on a null
   statement: the expression is analysed, not evaluated, the attribute
   may be ignored.  libc++'s __assume is [[__assume__(__cond)]]; */
static int calls;
static int side() { calls++; return 1; }
inline void assume_cond(bool cond) { [[__assume__(cond)]]; }
int f(int x)
{
    [[assume(x > 0)]];
    [[clang::assume(x != 3)]];
    [[assume(side())]];
    return x;
}
int main()
{
    assume_cond(true);
    if (f(5) == 5 && calls == 0)
        return 0;
    return 1;
}

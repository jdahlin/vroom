/* cxx-run-vflags: -fvir-cxx=only */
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
/* a true assumption keeps a constant evaluation constant */
constexpr int h(int b)
{
    [[assume(b > 0)]];
    return b;
}
static_assert(h(2) == 2);
int main()
{
    assume_cond(true);
    if (f(5) == 5 && calls == 0)
        return 0;
    return 1;
}

/* [abi:calls] x86_64-pc-windows-msvc, built straight to VIR: a class of 1, 2, 4 or 8 bytes in one
   register, any other by the address of a copy, an in-memory result through a hidden pointer,
   and _Complex arithmetic (the runtime helpers' own convention) */
struct P {
    int a, b;
};
struct Q {
    long long a, b, c;
};
struct S {
    char c;
};
__attribute__((noinline)) static int f(int x, P p, Q q, double d, S s)
{
    return x + p.a + p.b + static_cast<int>(q.c) + static_cast<int>(d) + s.c;
}
__attribute__((noinline)) static P g(int a)
{
    return {a, a + 1};
}
__attribute__((noinline)) static Q h(int a)
{
    return {a, a, a + 2};
}
__attribute__((noinline)) static _Complex double mul(_Complex double a,
                                                     _Complex double b)
{
    return a * b;
}
int main()
{
    P p = g(3);
    Q q = h(5);
    S s = {1};
    if (f(1, p, q, 2.0, s) != 1 + 3 + 4 + 7 + 2 + 1)
        return 1;
    _Complex double z = mul(__builtin_complex(1.0, 2.0), __builtin_complex(3.0, 4.0));
    if (__real__ z != -5.0 || __imag__ z != 10.0)
        return 2;
    return 0;
}

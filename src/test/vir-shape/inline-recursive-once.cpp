// The VIR inliner copies a recursive callee into its caller once: the calls
// the copy holds stay calls.  Round after round it expanded fib(10) into main
// 261 times, up to the caller's size limit, and each round canonicalised again
// (data.cpp: 6.8 M instructions at -O1, 49 M at -O2).  One of fib's two calls is a loop by then.
// ROW: none
// TARGETS: x64 a64
// FLAGS: -fvir-cxx=only
// COUNT: main: call.*: 1
int fib(int n)
{
    if (n < 2)
        return n;
    return fib(n - 1) + fib(n - 2);
}
int main()
{
    int total = 0;
    for (volatile int i = 0; i < 3; i++)
        total += fib(i + 7);
    return total & 255;
}

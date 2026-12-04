// [dcl.fct.default]/9 with [expr.prim.lambda.closure]: a lambda in a default
// argument whose own parameter has the name of an earlier parameter of the
// function names its own (LLVM's MachineCFGPrinter.h: a lambda with a
// parameter Node in the default argument of a function with one)
struct S {
    static int label(int N, int (*H)(int) = [](int N) { return N + 1; })
    {
        return H(N);
    }
};

static int f(int N, int (*H)(int, int) = [](int a, int N) { return a * N; })
{
    return H(N, 2);
}

int main()
{
    if (S::label(4) != 5)
        return 1;
    if (f(3) != 6)
        return 2;
    return 0;
}

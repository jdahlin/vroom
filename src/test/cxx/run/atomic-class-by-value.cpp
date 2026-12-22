// std: c++20
/* cxx-run-flags: -fsema2 */
/* cxx-run-requires: os!=windows */
/* (not on Windows: sema2 passes no _Atomic class by value in the Microsoft
   ABI) */
/* [ext:clang_atomic] an _Atomic class as a parameter and a result */
struct Pair {
    int a, b;
};
typedef _Atomic(Pair) AP;

static AP made(int a, int b)
{
    return Pair{a, b};
}

static int by_value(AP p)
{
    Pair read = __c11_atomic_load(&p, __ATOMIC_SEQ_CST);
    return read.a * 10 + read.b;
}

int main()
{
    if (by_value(made(3, 4)) != 34)
        return 1;
    return by_value(made(7, 8)) != 78;
}

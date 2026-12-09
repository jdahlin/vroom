// [ext:gnu_attributes] an always_inline function that reaches itself is
// inlined until the cycle and called from there
/* cxx-run-vflags: -fvir-cxx=only */
/* cxx-run-symbols-differ: which function of a mutual cycle stays a call (clang calls odd) */
__attribute__((always_inline)) inline int factorial(int n)
{
    return n <= 1 ? 1 : n * factorial(n - 1);
}

__attribute__((always_inline)) inline int odd(int n);
__attribute__((always_inline)) inline int even(int n)
{
    if (n == 0)
        return 1;
    return odd(n - 1);
}
__attribute__((always_inline)) inline int odd(int n)
{
    if (n == 0)
        return 0;
    return even(n - 1);
}

template <class T> __attribute__((always_inline)) inline T sum(const T *p, int n)
{
    return n ? *p + sum(p + 1, n - 1) : T();
}

int main()
{
    volatile int six = 6, seven = 7;
    int values[4] = {1, 2, 3, 4};
    if (factorial(six) != 720 || !even(six) || odd(six) || !odd(seven))
        return 1;
    return sum(values, 4) != 10;
}

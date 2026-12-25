/* cxx-run-flags: -std=c++20 -fsema2 */
/* rounds of inlining: which calls go in is decided by the caller's
   size, which -g once counted differently (vtest dwarf compares the code) */
int counted;

__attribute__((always_inline)) inline int odd(int n);
__attribute__((always_inline)) inline int even(int n)
{
    counted += 3;
    if (n == 0)
        return 1;
    return odd(n - 1);
}
__attribute__((always_inline)) inline int odd(int n)
{
    int less = n - 1;
    if (n == 0)
        return 0;
    return even(less);
}

template <int N> inline int tree(int x)
{
    static int calls;
    int left = x + N;
    int right = left * 5;
    calls++;
    return tree<N - 1>(left) + tree<N - 1>(right) + calls;
}
template <> inline int tree<0>(int x)
{
    return x;
}

int main()
{
    volatile int six = 6;
    int small = six;
    int sum = tree<6>(small);
    if (!even(six) || odd(six) || even(small + 1) || counted != 11 * 3)
        return 1;
    return sum == 0;
}

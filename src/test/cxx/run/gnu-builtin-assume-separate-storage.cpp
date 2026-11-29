/* [ext:clang_builtin_functions] __builtin_assume_separate_storage(p, q): libc++
   calls it in std::error_category's comparisons.  A hint: nothing is emitted,
   both pointers are evaluated once, and __has_builtin answers 1. */
#if !__has_builtin(__builtin_assume_separate_storage)
#error __builtin_assume_separate_storage is a builtin
#endif
extern "C" int printf(const char *, ...);

static int calls;

static int *next(int *p)
{
    calls++;
    return p + 1;
}

static int sum(int *a, int *b, int n)
{
    int s = 0;

    __builtin_assume_separate_storage(a, b);
    for (int i = 0; i < n; i++) {
        a[i] += b[i];
        s += a[i];
    }
    return s;
}

int main()
{
    int a[4] = {1, 2, 3, 4}, b[4] = {10, 20, 30, 40};

    __builtin_assume_separate_storage(next(a), next(b));
    printf("%d %d\n", sum(a, b, 4), calls);
    return 0;
}

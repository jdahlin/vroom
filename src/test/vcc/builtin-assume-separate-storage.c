/* __builtin_assume_separate_storage(p, q): a hint that emits nothing; both
 * pointers are evaluated once, with their side effects, and __has_builtin
 * answers 1 as clang's does. */
int printf(const char *, ...);
#if !__has_builtin(__builtin_assume_separate_storage)
#error __builtin_assume_separate_storage is a builtin
#endif
static int calls;
__attribute__((noinline)) static int *next(int *p)
{
    calls++;
    return p + 1;
}
__attribute__((noinline)) static int sum(int *a, int *b, int n)
{
    int s = 0;

    __builtin_assume_separate_storage(a, b);
    for (int i = 0; i < n; i++) {
        a[i] += b[i];
        s += a[i];
    }
    return s;
}
int main(void)
{
    int a[4] = {1, 2, 3, 4}, b[4] = {10, 20, 30, 40};

    __builtin_assume_separate_storage(next(a), next(b));
    printf("%d %d\n", sum(a, b, 4), calls);
    return 0;
}

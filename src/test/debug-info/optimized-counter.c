/* The loop counter in optimized code (PLAN-debuginfo D5d).  -O1 strength-reduces the counter to a
   byte offset and has no value for it (TODO.md), so this one runs at -O2. */
/* LEVELS -O2 */
/* PRINT i */
__attribute__((noinline)) int g(int x) { return x + 1; }
__attribute__((noinline)) void use(int *p)
{
    __asm__ volatile("" : : "r"(p) : "memory");
}
__attribute__((noinline)) int f(int n)
{
    int arr[4] = {1, 2, 3, n};

    use(arr);
    int s = 0;
    for (int i = 0; i < 4; i++) {
        s += g(arr[i]); /* STOP */
    }
    use(&n);
    return s + n;
}
int main(void) { return f(7) != 20; }

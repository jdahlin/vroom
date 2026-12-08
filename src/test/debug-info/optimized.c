/* Values of locals in optimized code (PLAN-debuginfo D5d): in registers, in
   memory and across a loop and calls. */
/* LEVELS -O1 -O2 */
/* PRINT n arr s i */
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

/* A local of a realigned frame, left in memory, at -O2 (PLAN-debuginfo D5d). */
/* LEVELS -O2 */
/* PRINT a[0] a[1] a[2] a[3] */
__attribute__((noinline)) void use(int *p)
{
    __asm__ volatile("" : : "r"(p) : "memory");
}
__attribute__((noinline)) int f(int n)
{
    _Alignas(64) int a[4] = {1, 2, 3, n};

    use(a);
    use(a); /* STOP */
    return a[0] + a[3];
}
int main(void) { return f(7) != 8; }

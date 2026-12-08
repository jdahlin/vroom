/* Locals folded to constants and stored nowhere, at -O2 (PLAN-debuginfo D5e): each is
   described, in its declaration's scope, also after an inner block assigns it again. */
/* LEVELS -O1 -O2 */
/* PRINT k n c x */
__attribute__((noinline)) void use(long v)
{
    __asm__ volatile("" : : "r"(v) : "memory");
}
__attribute__((noinline)) void f(void)
{
    int k = 77;
    long n = -5;
    signed char c = -1;
    int x = 7;

    use(0);
    {
        x = 7;
        use(x);
    }
    use(k + n + c + x); /* STOP */
    use(1);
}
int main(void)
{
    f();
    return 0;
}

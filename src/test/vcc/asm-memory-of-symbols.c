/* memory operands that are symbols, a constant or an element of a local array: named in the text, so that they take no
   register */
int printf(const char *, ...);
static const int table[8] = {1, 2, 3};
int global = 10;
__attribute__((noinline)) int constant(void)
{
    int r = 0;
#ifdef __x86_64__
    __asm__("movl %1, %0" : "=r"(r) : "m"(table[1]));
#else
    r = table[1];
#endif
    return r;
}
__attribute__((noinline)) int sum(int rounds)
{
    int r = 0;
    int local[4] = {0};
    for (int i = 0; i < rounds; i++) {
        local[i & 3] = i;
#ifdef __x86_64__
        __asm__("addl %1, %0\n\taddl %2, %0\n\taddl %3, %0" : "+r"(r) : "m"(table[2]), "m"(global), "m"(local[1]));
#else
        r += table[2] + global + local[1];
#endif
    }
    return r;
}
__attribute__((noinline)) void store(int value)
{
#ifdef __x86_64__
    __asm__("movl %1, %0" : "=m"(global) : "r"(value));
#else
    global = value;
#endif
}
int main(void)
{
    int before = sum(9);
    store(20);
    printf("%d %d %d\n", constant(), before, sum(9));
    return 0;
}

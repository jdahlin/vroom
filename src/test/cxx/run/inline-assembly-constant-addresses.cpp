/* cxx-run-flags: -std=c++20 */
/* cxx-run-requires: cpu=x86_64, os!=windows */
/* [ext:gnu_asm]: a memory operand that is an address known at link time takes no register, the clobbered registers of the
   vector extensions, and the constraint A (rax or rdx) */
static const int table[8] = {1, 2};
int global = 5;
struct Two {
    int a, b;
};
static Two two = {3, 4};
static int sum(int *p)
{
    int r;
    int local = 40;
    asm("movl %1,%0\n addl %2,%0\n addl %3,%0\n addl %4,%0\n addl %5,%0"
        : "=&r"(r)
        : "m"(table[1]), "m"(local), "m"(two.b), "m"(*p), "m"(global));
    return r;
}
static int loop(int n)
{
    int r = 0, l[4] = {0, 0, 0, 0};
    for (int i = 0; i < n; i++) {
        l[i & 3] = i;
        asm("addl %1,%0\n addl %2,%0" : "+r"(r) : "m"(table[1]), "m"(l[1]));
    }
    return r;
}
static long either()
{
    long t;
    asm("movl $5, %%eax" : "=A"(t));
    return t;
}
static double kept(double d)
{
    asm volatile("" ::: "cc", "xmm0", "ymm3", "xmm5", "xmm15", "memory");
    return d + 1;
}
int main()
{
    int seven = 7;
    if (sum(&seven) != 2 + 40 + 4 + 7 + 5)
        return 1;
    if (loop(6) != 2 * 6 + 0 + 1 + 1 + 1 + 1 + 5)
        return 2;
    return either() != 5 || kept(1.5) != 2.5;
}

/* [ext:gnu_asm_statements] an asm's clobbers are its string-literals: the
   statement's ';' is none (it was an empty one, which made VIR refuse
   PartitionAlloc's asm volatile("" : : "r"(p) : "memory")). */
#include <stdio.h>

__attribute__((noinline)) int sum(const int *p, int n)
{
    int s = 0;
    for (int i = 0; i < n; i++) {
        s += p[i];
        __asm__ __volatile__("" : : "r"(p) : "memory");
    }
    __asm__ volatile("" ::: "cc", "memory");
    return s;
}

int main()
{
    int a[5] = {1, 2, 3, 4, 5};
    printf("%d\n", sum(a, 5));
    return 0;
}

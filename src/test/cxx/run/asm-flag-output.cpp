/* cxx-run-requires: cpu=x86_64 */
/* [ext:gnu_asm_statements] a flag output "=@cc<condition>" (x86-64): the
   condition after the asm as a value, in the output's register; the C++ front
   end refused the '@' ("an asm constraint of this form"). */
#include <stdio.h>

__attribute__((noinline)) bool equal(long a, long b)
{
    bool r;
    __asm__("cmp %2, %1" : "=@cce"(r) : "r"(a), "r"(b));
    return r;
}

__attribute__((noinline)) int below(unsigned a, unsigned b)
{
    int r;
    __asm__("cmp %2, %1" : "=@ccb"(r) : "r"(a), "r"(b) : "cc");
    return r;
}

int main()
{
    int a = equal(3, 3), b = equal(3, 4), c = below(1, 2), d = below(2, 1);
    printf("%d %d %d %d\n", a, b, c, d);
    if (a != 1 || b != 0 || c != 1 || d != 0)
        return 1;
    return 0;
}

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
    printf("%d %d %d %d\n", equal(3, 3), equal(3, 4), below(1, 2), below(2, 1));
    return 0;
}

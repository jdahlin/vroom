/* clang's minsize attribute (LLVM's LLVM_ATTRIBUTE_MINSIZE): an
   optimization hint that changes no meaning. */
#include <stdio.h>

__attribute__((minsize)) static int add(int a, int b) { return a + b; }

struct Counter {
    int n = 0;
    __attribute__((minsize)) void bump() { n += add(n, 1); }
};

int main()
{
    Counter c;
    c.bump();
    c.bump();
    printf("%d\n", c.n);
    return 0;
}

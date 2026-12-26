/* abi-cxx-x86_64 */
#include "shared.h"
extern "C" int printf(const char *, ...);
int main()
{
    Mixed b = give(3);
    printf("%ld\n", take(1, One{2}, b, Derived{{5}, 6}, Elements{7, {8, 9}}, 10, 11));
    printf("%ld\n", sum(2, b, 3, give(5), 7));
}

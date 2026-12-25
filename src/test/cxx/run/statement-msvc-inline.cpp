/* [ext:clang_attributes] msvc::noinline and msvc::forceinline on a
   statement are clang::noinline and clang::always_inline's spelling; the
   statement was refused as "an attribute that changes the program". */
#include <stdio.h>

__attribute__((noinline)) int twice(int x)
{
    return 2 * x;
}

int main()
{
    int a = 0, b = 0;
    [[msvc::noinline]] a = twice(3);
    [[msvc::forceinline]] b = twice(4);
    printf("%d %d\n", a, b);
    if (a != 6 || b != 8)
        return 1;
    return 0;
}

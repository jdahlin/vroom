/* [ext:gnu_asm_statements] "asm goto" with only a template and no ':' is a
   basic asm that takes the qualifier (clang accepts it; the parser wanted
   "':' to begin the labels of the asm goto"). */
#include <stdio.h>

int main()
{
    int x = 1;
    __asm goto("nop");
    asm volatile goto("");
    printf("%d\n", x);
    return 0;
}

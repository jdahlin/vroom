/* a trap after output: reported as a signal, the output kept */
#include <stdio.h>

int main(void)
{
    printf("before\n");
    fflush(stdout);
    __builtin_trap();
}

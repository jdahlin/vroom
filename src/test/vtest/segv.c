/* vtest: signal 11 */
#include <stdio.h>
int main(void)
{
    int *p = 0;
    puts("before");
    *p = 1;
    return 0;
}

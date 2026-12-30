//% xfail kind=__unordtf2 bug=#2064
//% flags -static
#include <stdio.h>
#include <string.h>

int main(void)
{
    char text[16];
    snprintf(text, sizeof text, "%.2f", 1.5);
    return strcmp(text, "1.50");
}

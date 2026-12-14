/* `v++ link-linux.c -lm -o x`: the driver compiles and links for x86-64 Linux (driver/link-linux.cpp:
   start files, libc, libm, libgcc) and the program runs: it returns 0 when libc and libm work. */
#include <math.h>
#include <stdio.h>
#include <string.h>

int main(int argc, char **argv)
{
    char text[32];

    snprintf(text, sizeof text, "%d:%s", argc, "ok");
    if (strcmp(text, "1:ok") != 0)
        return 1;
    if (sqrt(16.0) != 4.0)
        return 2;
    return 0;
}

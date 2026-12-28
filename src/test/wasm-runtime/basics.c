/* arguments, standard input, a long double through printf, a heap that grows past the module's first pages;
   the exit status is the width of a pointer */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(int argc, char **argv)
{
    char line[64] = {0};
    long double third = 1.0L / 3.0L;
    unsigned sum = 0;
    for (int i = 1; i < argc; i++)
        printf("argument %d: %s\n", i, argv[i]);
    if (fgets(line, sizeof line, stdin))
        printf("input: %s", line);
    printf("%.20Lg\n", third);
    for (int i = 0; i < 40; i++) { /* 40 MB, kept */
        unsigned char *block = malloc(1 << 20);
        if (!block)
            return 1;
        memset(block, i + 1, 1 << 20);
        sum += block[(1 << 20) - 1];
    }
    printf("sum %u\n", sum);
    fprintf(stderr, "to standard error\n");
    return (int)sizeof(void *);
}

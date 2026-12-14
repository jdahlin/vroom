/* vcc-stdin: hello\nsecond line\n */
/* vcc-args: one two three */
/* vcc-timeout: 5 */
#include <stdio.h>
#include <string.h>

int main(int argc, char **argv)
{
    char line[64];
    if (argc != 4 || strcmp(argv[1], "one") || strcmp(argv[3], "three"))
        return 1;
    if (!fgets(line, sizeof line, stdin) || strcmp(line, "hello\n"))
        return 2;
    if (!fgets(line, sizeof line, stdin) || strcmp(line, "second line\n"))
        return 3;
    if (fgets(line, sizeof line, stdin))
        return 4;
    printf("argc=%d\n", argc);
    return 0;
}

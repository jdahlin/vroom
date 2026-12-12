/* The host process interface must preserve argument boundaries and exit code. */
#include <stdio.h>
#include <string.h>
#include "port/process.h"

static char first[] = "pretend name\\";
static char plain[] = "plain";
static char empty[] = "";
static char spaces[] = "two words";
static char quote[] = "a\"b";
static char slash_quote[] = "a\\\"b";
static char trailing[] = "trailing\\";
static char multiple[] = "two\\\\";
static char slash_space[] = "x\\ y";

int main(int argc, char **argv)
{
    if (argc > 1) {
        const char *expected[] = {plain, empty, spaces, quote, slash_quote,
                                  trailing, multiple, slash_space};
        if (argc != 9 || strcmp(argv[0], first))
            return 10;
        for (int i = 0; i < 8; ++i)
            if (strcmp(argv[i + 1], expected[i]))
                return 11 + i;
        return 37;
    }
    char *args[] = {first, plain, empty, spaces, quote, slash_quote,
                    trailing, multiple, slash_space, nullptr};
    int result = port::process_run(argv[0], args);
    if (result != 37) {
        printf("FAIL: child returned %d\n", result);
        return 1;
    }
#if defined(_WIN32)
    /* A literal quote cannot be represented in the CRT's argv[0]. */
    char invalid_first[] = "bad\"name";
    char *invalid[] = {invalid_first, nullptr};
    if (port::process_run(argv[0], invalid) != 1)
        return 2;
    /* The Windows command-line limit includes the NUL. */
    char too_long[32768];
    memset(too_long, 'x', sizeof too_long - 1);
    too_long[sizeof too_long - 1] = 0;
    char *large[] = {argv[0], too_long, nullptr};
    if (port::process_run(argv[0], large) != 1)
        return 2;
#endif
    puts("ok");
    return 0;
}

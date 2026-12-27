/* vtest where the suites are not built (a musl host: their loader is glibc's): only `vtest --tests`, the test
   list's runner, so that every host runs its tests the same way. */
#include "test-list.h"
#include <stdio.h>
#include <string.h>

int main(int argc, char **argv)
{
    if (argc < 2 || strcmp(argv[1], "--tests")) {
        fputs("vtest: this host's vtest has only --tests (the suites need "
              "glibc)\n",
              stderr);
        return 4;
    }
    return vtest_suite::test_list_main(argc, argv);
}

/* __has_warning knows clang's groups whose names are no plain lower-case
 * words too. */
#include <stdio.h>

int main(void)
{
#if !__has_warning("-W#warnings") || !__has_warning("-W#pragma-messages") ||   \
    !__has_warning("-WCL4") || !__has_warning("-Wunused")
    puts("known");
#endif
#if __has_warning("-W") || __has_warning("-Wno-such-group")
    puts("unknown");
#endif
    puts("done");
    return 0;
}

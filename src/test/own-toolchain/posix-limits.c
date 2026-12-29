//% xfail kind=PATH_MAX bug=T-own-toolchain
/* <limits.h> is the compiler's and libc's: POSIX's limits come from the second. */
#include <limits.h>

int main(void)
{
    return PATH_MAX >= _POSIX_PATH_MAX && CHAR_BIT == 8 ? 0 : 1;
}

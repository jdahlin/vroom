//% xfail kind=__need_size_t bug=T-own-toolchain
/* libc asks <stddef.h> for one type at a time, and then no other name may appear. */
#define __need_size_t
#include <stddef.h>
#ifdef offsetof
#error stddef.h gave more than __need_size_t
#endif
size_t size = 1;
#include <stddef.h>
struct pair {
    char first;
    int second;
};

int main(void)
{
    return offsetof(struct pair, second) == 4 && size == 1 ? 0 : 1;
}

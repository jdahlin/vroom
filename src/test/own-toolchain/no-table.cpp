/* A frame that no table covers ends the search: std::terminate, no crash and no handler above. */
#include <exception>
#include <stdlib.h>

extern "C" void uncovered(void (*callback)());
asm(".text\n"
    ".type uncovered, %function\n"
    "uncovered:\n"
#if defined(__x86_64__)
    "    sub $8, %rsp\n"
    "    call *%rdi\n"
    "    add $8, %rsp\n"
#else
    "    stp x29, x30, [sp, #-16]!\n"
    "    blr x0\n"
    "    ldp x29, x30, [sp], #16\n"
#endif
    "    ret\n"
    ".size uncovered, . - uncovered\n");

static void throws()
{
    throw 1;
}

int main()
{
    std::set_terminate([] { _Exit(0); });
    try {
        uncovered(throws);
    } catch (...) {
        return 1;
    }
    return 2;
}

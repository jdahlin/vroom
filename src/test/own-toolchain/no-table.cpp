/* A frame that no table covers ends the search: std::terminate, no crash and no handler above. */
#include <exception>
#include <stdlib.h>

extern "C" void uncovered(void (*callback)());
asm(".text\n"
    ".type uncovered, @function\n"
    "uncovered:\n"
    "    sub $8, %rsp\n"
    "    call *%rdi\n"
    "    add $8, %rsp\n"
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

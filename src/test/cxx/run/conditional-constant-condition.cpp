// A ?: whose condition is a constant builds only the operand it chooses, as
// clang at -O0 (the kernel's _IOC_TYPECHECK): the other names a variable
// that nothing defines, so the program links only without it.
#include <stdio.h>

extern unsigned int never_defined;
extern int never_called();

unsigned pick(unsigned cmd)
{
    cmd = (cmd == (2U | (((sizeof(int) == sizeof(int[1]) &&
                           sizeof(int) < 16384)
                              ? sizeof(int)
                              : never_defined)
                         << 16)))
              ? 5
              : 6;
    return cmd;
}

int other(int x)
{
    return sizeof(long) < 2 ? never_called() : x + 1;
}

int main()
{
    printf("%u %u %d\n", pick(2U | (4u << 16)), pick(3), other(41));
    return pick(2U | (4u << 16)) != 5 || other(1) != 2;
}

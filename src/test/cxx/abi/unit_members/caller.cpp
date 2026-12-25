/* abi-vflags: -fno-sema2 */
/* abi-cxx-x86_64: also built and run for x86-64 Linux (vcc-abi.py) */
#include <stdio.h>

#define UNIT 10
#include "shared.h"

int main()
{
    printf("members: %d %d\n", members_of_unit(), members_in_callee());
    printf("type information the same: %d\n",
           address_of(typeid(&unnamed)) == type_in_callee());
    return 0;
}

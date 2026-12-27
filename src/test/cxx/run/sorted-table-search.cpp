// sorted-table (vir/pass/sorted-table.cpp) on a C++ constant array, whose elements the
// code generator has as the object's bytes: the binary search gives the loop's index for
// every key.
#include <stdio.h>

static const unsigned short limits[] = {3,   7,   12,  20,  33,  54,
                                        88,  143, 232, 376, 609, 986};
static unsigned short copy[] = {3, 7, 12, 20, 33, 54, 88, 143, 232, 376, 609, 986};

__attribute__((noinline)) static unsigned bucket(unsigned v)
{
    unsigned i;
    for (i = 0; i < 12; i++)
        if (v <= limits[i])
            break;
    return i;
}

__attribute__((noinline)) static unsigned reference(unsigned v)
{
    unsigned i;
    for (i = 0; i < 12; i++)
        if (v <= copy[i])
            break;
    return i;
}

int main()
{
    unsigned bad = 0;
    for (unsigned v = 0; v < 1200; v++)
        bad += bucket(v) != reference(v);
    printf("%u\n", bad);
    return bad != 0;
}

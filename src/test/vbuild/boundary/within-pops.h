// takes back what an includer pushed, if one did
#ifndef WITHIN_POPS_H
#define WITHIN_POPS_H
#pragma pop_macro("WITHIN_VALUE")
inline int popped()
{
    return 1;
}
#endif

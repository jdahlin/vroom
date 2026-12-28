// missed: the file it includes was read without its macro
#define ADDED_WIDE
#include "added-c.h"
added_c_int wide(added_c_int x)
{
    return x + sizeof(added_c_int);
}

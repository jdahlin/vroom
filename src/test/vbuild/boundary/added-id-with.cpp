// shared: the second header alone declares what the first does in the file
#include "added-second.h"
added_wide wide(added_wide x)
{
    return x + 1;
}

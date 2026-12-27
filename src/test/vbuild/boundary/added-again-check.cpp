// shared: the header is read again with another macro, as <assert.h> after
// NDEBUG; each inclusion is the unit's own, and the object the command's.
#include "added-check.h"
int checked(int x)
{
    return ADDED_CHECK(x > 0);
}
#define ADDED_NO_CHECK
#include "added-check.h"
int unchecked(int x)
{
    return ADDED_CHECK(x > 0);
}

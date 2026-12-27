// missed: the header is read again with another macro, as <assert.h> after
// NDEBUG.  Each inclusion is the unit's own, and what added.h's reading of
// it declared is not the unit's: its redeclaration depends on that.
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

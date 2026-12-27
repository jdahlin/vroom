// shared: the file it reaches was the second, in added.h, to include a file
// whose first inclusion does more; for this unit it is the first, and the
// depfile has what that includes, where it includes it
#include "added-a.h"
#include "added-second.h"
int second_only(int x)
{
    return a::twice(x) + second_part();
}

// shared: the file it reaches was the second, in added.h, to include a file
// whose first inclusion does more; for this unit it is the first, and the
// depfile has what that includes, where it includes it
#include "added-a.h"
#include "added-second.h"
// (and a typedef that a file it does not include declared first)
added_twice second_twice = 2;
// (and one that added-second.h declares only if added-first.h has not)
added_id second_id = 3;
int second_only(int x)
{
    return a::twice(x) + second_part();
}

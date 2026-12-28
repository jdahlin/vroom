// shared: both headers, in the order of the file vbuild chose
#include <chosen-first.h>
#ifdef CHOSEN_ELSEWHERE
#include <chosen-elsewhere.h> // (no such file: not in the one vbuild writes)
#endif
#include <chosen-second.h>
chosen_size one(Second<int> s)
{
    return first_size(s.size());
}

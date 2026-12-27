// shared: both headers, in the order of the file vbuild chose
#include <chosen-first.h>
#include <chosen-second.h>
chosen_size one(Second<int> s)
{
    return first_size(s.size());
}

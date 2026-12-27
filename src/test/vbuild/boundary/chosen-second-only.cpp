// shared: chosen-second.h declares chosen_size itself here; in the file
// chosen-first.h had, and each declares it again
#include <chosen-second.h>
chosen_size second_only(Second<char> s)
{
    return s.size();
}

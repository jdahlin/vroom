// missed: chosen-second.h declares chosen_size itself here, and did not in
// the file, where chosen-first.h had
#include <chosen-second.h>
chosen_size second_only(Second<char> s)
{
    return s.size();
}

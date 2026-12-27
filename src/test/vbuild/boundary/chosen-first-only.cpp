// shared: one of the file's headers; the other's declarations are not its
#include <chosen-first.h>
#ifdef CHOSEN_ELSEWHERE
#include <chosen-elsewhere.h> // (no such file: not in the one vbuild writes)
#endif
chosen_size first_only()
{
    return first_size(3);
}

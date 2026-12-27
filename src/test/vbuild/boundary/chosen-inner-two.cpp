// shared: <chosen-inner.h> does not compile by itself, which vbuild finds
// when it compiles the file it chose, and leaves it out
#define CHOSEN_OUTER
#include <chosen-inner.h>
#include <chosen-first.h>
chosen_size inner_two()
{
    return first_size(inner() + 1);
}

// shared: one of the file's headers; the other's declarations are not its
#include <chosen-first.h>
chosen_size first_only()
{
    return first_size(3);
}

// shared: (the headers reach the file because two sources have them)
#include <chosen-first.h>
#include "chosen-own.h"
chosen_size two()
{
    return first_size(own().size());
}

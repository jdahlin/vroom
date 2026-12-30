/* The last compile of a process gives its headers' tokens back early; the module file is made from a
   second reading of the source, which needs them. */
module;
#include <stddef.h>
export module reads_header;
export size_t size_of_nothing()
{
    return 0;
}

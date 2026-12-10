/* [expr.delete]: delete of a void * before C++26 (clang warns,
   -Wdelete-incomplete): the unsized global operator delete, no destructor */
/* cxx-run-flags: -Wno-delete-incomplete */
#include <stdlib.h>

static int freed;
void operator delete(void *p) noexcept
{
    if (p)
        freed++;
    free(p);
}

static void release(void *p) { delete p; }

int main()
{
    release(new int(3));
    release(nullptr);
    if (freed != 1)
        return 1;
    return 0;
}

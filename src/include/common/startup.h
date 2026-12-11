#ifndef VCC_COMMON_STARTUP_H
#define VCC_COMMON_STARTUP_H
/*
 * Code that runs before main or when the program exits, as a namespace-scope
 * object (what `__attribute__((constructor))` and `((destructor))` were):
 *
 *   static void tables_init();
 *   static common::AtStartup tables_startup{tables_init};
 *
 * The order among objects of different files is unspecified, as it was for
 * the attributes: a function that needs another file's tables calls that
 * file's accessor, as any static initializer must.
 */
#include <stdlib.h>

namespace common
{

struct AtStartup {
    explicit AtStartup(void (*f)())
    {
        f();
    }
};

struct AtExit {
    explicit AtExit(void (*f)())
    {
        atexit(f);
    }
};

} // namespace common
#endif

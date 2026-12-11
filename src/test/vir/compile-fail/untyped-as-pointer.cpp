// EXPECT: no viable conversion
// a value of unknown type becomes a vir::Pointer only explicitly (which checks its type)
#include "vir/build.h"

void test(vir::TypedValue v)
{
#ifdef WRONG
    vir::Pointer p = v;
#else
    vir::Pointer p = vir::Pointer(v);
#endif
    (void)p;
}

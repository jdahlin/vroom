#ifndef VCC_FRONTEND_C_LOWER_H
#define VCC_FRONTEND_C_LOWER_H
/* C's lowering (src/frontend/cplusplus/c/lower/), a module above the code generator */
#include "frontend/cplusplus/c/cc.h"

namespace cc::lower
{

/* codegen_unit_emit for C's units, which makes their functions by C's own lowering */
int unit_emit(Unit *c, const Options *o);

} // namespace cc::lower
#endif

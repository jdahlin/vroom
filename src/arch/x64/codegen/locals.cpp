/* x86 persistent scalar homes. Selection and escape policy live in opt/locals.c;
   this file only supplies physical homes and preserves the System V ABI. */
#include "common/literal.h"
#include "x64-internal.h"
#include "common/span.h"

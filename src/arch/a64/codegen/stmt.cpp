/* vcc code generator: local initialisers, cleanups, statements */
#include "common/literal.h"
#include "../../../codegen/codegen-internal.h"

/* ---------------- local initialisers ---------------- */

/* ---------------- cleanups ---------------- */

/* ---------------- statements ---------------- */

/*
 * A variable length array: the slot holds { pointer, sp before the
 * allocation, size in bytes }.  The array lives below sp like alloca's
 * memory; leaving its scope (block end, break, goto, return) restores sp
 * through the cleanup stack.
 */

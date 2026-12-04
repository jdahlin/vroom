/* vcc code generator: calls and inline expansion */
#include "../../../codegen/codegen-internal.h"
#include "common/span.h"

/*
 * The call proper: args are evaluated (vals); callee is a ref (direct) or a
 * value (indirect).  Returns the result value.
 */

/*
 * __builtin_memcpy/memmove/memset with a constant size: inline stores, as
 * clang at every -O and under -fno-builtin/-ffreestanding (LLVM's memcpy
 * intrinsic; the vDSO has no memcpy to call: get/put_unaligned in
 * lib/vdso/getrandom.c).  Plain memcpy() stays a call.  The value is dst.
 */

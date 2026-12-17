/* diag-flags: -Wundef */
#if NOT_A_MACRO || true || false
#endif
#pragma clang diagnostic error "-Wundef"
#if 0 && UNEVALUATED
#endif
#if ALSO_NOT
#endif
#pragma clang diagnostic ignored "-Wundef"
#if QUIET
#endif
#if defined( x y
#error not taken
#endif
#if 1 junk
#error not taken
#endif
#include ""

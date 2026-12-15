/*
 * What <math.h> on macOS makes an inline function but code compiled without
 * it (gcc.dg tests that declare it themselves) calls by name, written on the
 * bits; no C library.
 */
#include "runtime-internal.h"

#ifdef __APPLE__
int isnanf(float value)
{
    return __vccrt_float_is_nan(value);
}
#endif

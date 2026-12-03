/* vcc code generator, x86-64: __int128 (x64-internal.h).  Its values are 16-byte
 * frame objects held by address, as x87 long double's: add/adc and
 * sub/sbb, the bitwise operations and the low product inline, division,
 * variable shifts and float conversions through libgcc (__divti3 ...). */
#include "common/literal.h"
#include "x64-internal.h"

/* ---------------- libgcc calls ---------------- */

/* ---------------- arithmetic ---------------- */

/* ---------------- conversions ---------------- */

/* ---------------- arbitrary-width integer objects ---------------- */

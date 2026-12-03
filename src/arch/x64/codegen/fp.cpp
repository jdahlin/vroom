/* vcc code generator, x86-64: floating point (x64-internal.h).  float and double
 * in SSE registers (scalar ss/sd); long double on the x87 stack, its values
 * in 16-byte frame slots (the walker holds their addresses, as for records). */
#include "common/literal.h"
#include "x64-internal.h"
#include "common/span.h"

/* ---------------- __float128: libgcc calls ---------------- */

/*
 * An argument or result of a soft-float call: Q a __float128 object (its
 * address in r; one xmm register), X an x87 long double object (address;
 * 16 bytes on the stack in, st(0) out), D/F a double/float in xmm r, I an
 * integer in r (64 bits), W an __int128 object (address; rdi:rsi in,
 * rax:rdx out).
 */
enum { TQ, TX, TD, TF, TI, TW };
struct tfarg {
    int k, r;
};

/* ---------------- conversions ---------------- */

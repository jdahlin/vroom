/* One part of a volatile _Complex is read and written by an access without an alias tag.
 *
 * Why: __real__ and ++ of a volatile _Complex had the tag of double, which the verifier of VIR
 * refuses: nothing may be concluded about a volatile access (SPEC-vir.md 7.2).
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O2
 * FLAGS: -fvir-verify
 * TEXT: real: movsd
 * TEXT: set: movsd
 * TEXT: increment: addsd
 */
volatile _Complex double from, to;
double real(void) { return __real__ from; }
void set(double x) { __real__ to = x; }
void increment(void) { to++; }

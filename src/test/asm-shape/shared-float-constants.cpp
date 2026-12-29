/* A floating-point constant that straight-line code reads more than once is loaded once.
 *
 * Why: each read was 8 bytes of code, and a load of its own where it is the first operand.  An
 * unrolled loop's body in a function ran twice as long as the same code in the loop, whose
 * constants were in registers (Adobe's loop_unroll).
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O1 -O2
 * MATCH: twice: movsd.*rip
 * NO-MATCH: twice: movabs
 * NO-MATCH: twice: mulsd.*rip
 * MATCH: once: mulsd.*rip
 */
extern "C" double twice(double x, double y)
{
    return x * 3.25 + y * 3.25;
}
extern "C" double once(double x)
{
    return x * 3.25;
}

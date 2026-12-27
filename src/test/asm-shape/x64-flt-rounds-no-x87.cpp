/* FLT_ROUNDS without the x87 is 1, as clang has it: there is no control word
 * to read, and an x86 kernel's -mgeneral-regs-only code may not try.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O2
 * FLAGS: -mgeneral-regs-only
 * NO-TEXT: rounds: fnstcw
 */
extern "C" int rounds()
{
    return __builtin_flt_rounds();
}

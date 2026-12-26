/* __builtin_setjmp in a Microsoft-convention function saves no vector register where there are none.
 *
 * Why: such a function saves %xmm6 to %xmm15 for its caller, as a frame the jump skips or a System V callee may
 * have written them.  Without SIMD (a kernel) no code writes them, and the instructions that save them may trap.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O2
 * FLAGS: -mgeneral-regs-only
 * MATCH: destination: call
 * NO-MATCH: destination: %xmm
 */
void intermediate(void);
extern void *buffer[5];
__attribute__((ms_abi)) void destination(void)
{
    if (!__builtin_setjmp(buffer))
        intermediate();
}

/* A global register variable of the stack pointer reads the register, also in an operand of asm and inlined.
 *
 * Why: it was read from memory at a symbol named sp, which no object defines: the arm64 kernel did not link
 * (current_stack_pointer, in the operand of every per-CPU access).
 *
 * TARGET: aarch64-linux-gnu
 * LEVEL: -O2
 * TEXT: get: mov\s+x0, sp
 * NO-TEXT: get: adrp
 * TEXT: offset: mov\s+x\d+, sp
 * NO-TEXT: offset: adrp|\bbl\b
 * TEXT: output: mov\s+x\d+, sp
 * NO-TEXT: output: adrp|\bstr\b
 * TEXT: set: mov\s+sp, x\d+
 */
register unsigned long current_stack_pointer asm("sp");
unsigned long get(void) { return current_stack_pointer; }
static inline __attribute__((always_inline)) unsigned long own_offset(void)
{
    unsigned long r;
    asm("mrs %0, tpidr_el1" : "=r"(r) : "Q"(*(const unsigned long *)current_stack_pointer));
    return r;
}
unsigned long offset(void) { return own_offset(); }
void output(void) { asm volatile("nop" : "+r"(current_stack_pointer)); }
void set(unsigned long v) { current_stack_pointer = v; }

/* A global register variable of the stack pointer reads the register, also in an operand of asm.
 *
 * Why: it was read from memory at a symbol named rsp, which no object defines: the kernel has it in
 * current_stack_pointer and ASM_CALL_CONSTRAINT.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O2
 * TEXT: get: movq?\s+%rsp, %rax
 * NO-TEXT: get: rip
 * NO-TEXT: output: rip
 * TEXT: set: movq?\s+%r\w+, %rsp
 */
register unsigned long current_stack_pointer asm("rsp");
unsigned long get(void) { return current_stack_pointer; }
void output(void) { asm volatile("nop" : "+r"(current_stack_pointer)); }
void set(unsigned long v) { current_stack_pointer = v; }

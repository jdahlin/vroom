/* A thread-local is an operand of the instruction that uses it: one in %fs when its offset is known, and a load's
 * takes only the offset from the GOT when it is initial-exec.
 *
 * Why: every function of CPython that needs its thread state loaded it with three instructions (movq %fs:0, the
 * offset, the load), and the address is no value worth a register.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O1 -O2 -O3
 * TEXT: load: movq	%fs:here@TPOFF, %rax
 * TEXT: store: movq	%rdi, %fs:here@TPOFF
 * TEXT: member: movslq	%fs:both@TPOFF\+4, %rax
 * COUNT: far: ^\tmov: 2
 * TEXT: far: movq	%fs:\(%r11\), %rax
 */
__thread long here;
__thread struct { int a, b; } both;
extern __thread long there;
long load(void) { return here; }
void store(long v) { here = v; }
long member(void) { return both.b; }
long far(void) { return there; }

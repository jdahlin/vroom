/* -O0: a complex global's += reads and writes each part in place, as clang: movsd accum(%rip)
 * and accum+8(%rip), addsd, movsd back.  Not the pair copied into a temporary first (a volatile
 * one), not the high part's address in a register, not the sums moved through integer
 * registers to be stored.
 *
 * Why: llvm-test-suite mandel (emit: accum += X, 25 million calls).
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O0
 * TEXT: emit: \tmovsd\taccum\(%rip\), %xmm\d+
 * TEXT: emit: \tmovsd\t%xmm\d+, accum\+8\(%rip\)
 * NO-TEXT: emit: \tleaq\t
 * NO-TEXT: emit: \tmovq\t%xmm
 * TEXT: copy: \tmovq\t%r[a-z0-9]+, plain\+8\(%rip\)
 */
volatile _Complex double accum;
_Complex double plain;
void emit(_Complex double X) { accum += X; }
void copy(_Complex double X) { plain = X; }

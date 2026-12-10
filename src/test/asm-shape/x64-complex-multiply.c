/* A complex product's parts stay scalars, as clang's -O0: each NaN test is one read of the
 * part and a jnp, and the result reaches the addition as two doubles.  The helper's result
 * replaces them only when both parts are NaN (src/test/vcc/complex_multiply_infinite.c runs
 * that path).
 *
 * Why: llvm-test-suite mandel, z = z * z + c per iteration: the product was picked through a
 * pointer to one of two temporaries and copied through general registers, and each NaN test
 * read the part twice and branched on ZF and PF (jne, jp, jmp).
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O0
 * TEXT: m: \tucomisd\t(%xmm\d+), \1\n\tjnp\t
 * NO-TEXT: m: \tjne\t
 * NO-TEXT: m: \tmovsd\t-\d+\(%rbp\), %xmm1\n\tmovq\t%xmm0, %r
 */
_Complex double m(_Complex double z, _Complex double c) { return z * z + c; }

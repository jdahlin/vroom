/* -O0: y[i] += x reads and writes the element through one register: the builder converts the
 * address to a pointer once for both, not again for the store, which the allocator gave a
 * register of its own and a copy (movq %rax, %rcx).
 *
 * Why: llvm-test-suite spectral-norm and mvt, y[i] += A(i,j) * u[j] in the inner loop.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O0
 * TEXT: f: \tmovsd\t\((%r[a-z0-9]+)\), %xmm\d+\n\taddsd\t%xmm\d+, %xmm\d+\n\tmovsd\t%xmm\d+, \(\1\)
 * NO-TEXT: f: \tmovq\t%r[a-z0-9]+, %r[a-z0-9]+\n\tmovsd\t\(
 */
void f(double *y, double *u, int i, int j) { y[i] += u[j] * 2.0; }

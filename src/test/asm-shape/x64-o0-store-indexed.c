/* -O0: a[i] = v stores to the element as one operand, as clang: movl %eax, (%rcx,%rdx,4), not
 * a leaq of the address and a store through it.  The int's trunc from its i64 load goes right
 * after the load, so nothing comes between the address and its store.
 *
 * Why: llvm-test-suite Dhrystone (Proc8's array stores) and every -O0 array store of a value
 * read from a local.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O0
 * TEXT: g: \tmovl\t%e[a-z]+, \(%r[a-z0-9]+,%r[a-z0-9]+,4\)
 * NO-TEXT: g: \tleaq\t
 */
void g(int *a, int i, int v) { a[i] = v; }

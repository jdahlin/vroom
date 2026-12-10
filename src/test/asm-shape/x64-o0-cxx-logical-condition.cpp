/* -O0, C++: a && condition branches on each operand, as clang (and vcc's C front end): no bool
 * temporary stored and read back before the branch; an index read from an int slot is one
 * movslq of the slot.
 *
 * Why: llvm-test-suite Shootout-C++ heapsort (j < ir && ra[j] < ra[j + 1] in its inner loop),
 * 1.25 of clang's instructions.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O0
 * TEXT: _Z1fiiPd: \tcmpl\t-\d+\(%rbp\), %eax\n\tjge\t
 * TEXT: _Z1fiiPd: \tmovslq\t-\d+\(%rbp\), %rcx\n
 * NO-TEXT: _Z1fiiPd: \tmovb\t
 * NO-TEXT: _Z1fiiPd: \tsetae?\t
 */
int f(int j, int ir, double *ra)
{
    if (j < ir && ra[j] < ra[j + 1])
        j++;
    return j;
}

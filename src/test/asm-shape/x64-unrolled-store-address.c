/* The load and the store of an unrolled round are each an operand with base, index and displacement.
 *
 * Why: the simplifier behind the unroller makes one address of the two, which then is an lea of
 * its own in every round (simdcomp's driver, where clang has none).
 *
 * TARGET: x86_64-linux-gnu
 * TEXT: prefix: movl\t4\(%rdi,%r\w+,1\), (.|\n)*, 4\(%rdi,%r\w+,1\)
 * NO-TEXT: prefix: leaq
 */
void prefix(unsigned *in)
{
    unsigned last = 0;
    for (int i = 0; i < 128; i++)
        in[i] = last += in[i] >> 8;
}

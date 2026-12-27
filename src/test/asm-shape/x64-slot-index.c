/* An element of a local array is one operand, off(%rsp,index,scale), as clang has it.
 *
 * Why: Polybench/durbin copied one array to another with a lea of the local one in each round,
 * 1.32 of clang's instructions; the address needs no register either.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O1
 * NO-TEXT: element: \tleaq\t\d+\(%rsp\), %r(8|9|1[0-5]|[a-d]x)
 * TEXT: element: \tmovl\t\d*\(%rsp,%r\w+,4\), %\w+
 * TEXT: element: \tmovl\t%\w+, \d*\(%rsp,%r\w+,4\)
 */
int fill(int *);
int element(long i, long k, int v)
{
    int a[100];

    fill(a);
    a[i] = v;
    return a[k];
}

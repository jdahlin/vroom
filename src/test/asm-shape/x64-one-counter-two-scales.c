/* A counter that indexes elements of two sizes is one register, scaled in each address.
 *
 * Why: with a constant bound each size had a byte offset of its own to step: Shootout-C++/matrix's
 * product, 1.08 of clang's cycles at -O1 and 1.00 with one counter.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O1
 * TEXT: dot: \(%rsi,%(r\w+),8\)
 * TEXT: dot: \(%rdi,%(r\w+),4\)
 * COUNT: dot: addq\t\$: 1
 */
int dot(const int *a, int **b, int column)
{
    int sum = 0;
    for (int k = 0; k < 30; k++)
        sum += a[k] * b[k][column];
    return sum;
}

/* Ten products of a row and a column, each element behind a pointer of its own: too long for
 * unroll, which leaves nine rounds and more to the vectorizer, and no loop for that one.
 * unroll-left (vir/pass/unroll.cpp) makes it straight code behind them.
 *
 * Why: the counter and its test were a third of llvm-test-suite's Shootout/matrix, which took
 * 1.7 times clang's cycles.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O2
 * COUNT: product: imull: 10
 * WITHOUT: product: jl
 * WITHOUT: product: jne
 */
int product(int *const *row, int *const *column, int j)
{
    int sum = 0;

    for (int k = 0; k < 10; k++)
        sum += row[k][k] * column[k][j];
    return sum;
}

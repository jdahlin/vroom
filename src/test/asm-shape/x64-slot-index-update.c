/* An update of a local array's element is one instruction at -O0 too, though a plain variable's
 * is a load, an addition and a store (a variable is read again soon, from its last store).
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O0
 * TEXT: update: \taddl\t%\w+, -\d+\(%rbp,%r\w+,4\)
 */
int update(long i, int v)
{
    int a[4] = {1, 2, 3, 4};

    a[i] += v;
    return a[0];
}

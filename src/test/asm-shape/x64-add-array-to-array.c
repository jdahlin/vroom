/* a[i] += b[i] loads b[i] and adds it to memory.
 *
 * Why: the loads stood in the order of the source, a[i] first, and with b[i] between that load and
 * the store no read-modify-write was made (Shootout/ary3).
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O1
 * TEXT: add: addl\t%e\w+, \(%r\w+,%r\w+,4\)
 */
void add(int *a, const int *b, long n)
{
    for (long i = 0; i < n; i++)
        a[i] += b[i];
}

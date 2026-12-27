/* a[i++] four times a round is one index and displacements.
 *
 * Why: each step was the one before plus 1, sign-extended for its address: Shootout-C++/ary2's
 * loops of ten ran 1.55 of clang's instructions at -O1.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O1
 * FLAGS: -fno-vectorize
 * NO-TEXT: up: movslq\t%e\w+, %r\w+\n\tmovl
 * TEXT: up: 4\(%r\w+,%r\w+,4\)
 * TEXT: up: 12\(%r\w+,%r\w+,4\)
 * COUNT: up: addq\t\$4, %r\w+: 1
 * TEXT: down: -4\(%r\w+,%r\w+,4\)
 * TEXT: down: -12\(%r\w+,%r\w+,4\)
 */
void up(int *a, int n)
{
    for (int i = 0; i < n;) {
        a[i] = i;
        i++;
        a[i] = i;
        i++;
        a[i] = i;
        i++;
        a[i] = i;
        i++;
    }
}
void down(int *restrict a, const int *restrict b, int n)
{
    for (int i = n - 1; i >= 0;) {
        a[i] = b[i];
        --i;
        a[i] = b[i];
        --i;
        a[i] = b[i];
        --i;
        a[i] = b[i];
        --i;
    }
}

/* A loop whose variables are the same constants after every round computes nothing.
 *
 * Why: Misc/whetstone's module 6: j, k and l stay 1, 2 and 3, but each only because the others do,
 * so the loop made five products a round (1.15 of clang's cycles at -O1, with the loop below).
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O1
 * TEXT: steady: movl\t\$321, %eax
 * NO-TEXT: steady: mul
 * NO-TEXT: steady: cmp
 */
int steady(int n)
{
    int j = 1, k = 2, l = 3;
    for (int i = 0; i < n; i++) {
        j = j * (k - j) * (l - k);
        k = l * k - (l - j) * k;
        l = (l - k) * (k + j);
    }
    return j + 10 * k + 100 * l;
}

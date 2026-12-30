/* A compare that a branch above it answers is none, also where one is of signed numbers and the other of unsigned ones.
 *
 * Why: CPython asks whether a reference count is negative (an immortal object's) and then, unsigned, whether it is
 * below 3 << 30, which every count that is not negative is.
 *
 * TARGET: x86_64-linux-gnu aarch64-linux-gnu
 * LEVEL: -O1 -O2 -O3
 * NO-TEXT: count: 1073741824
 * COUNT: count: ^\t(cmpl|testl|cmp|tst|cbz|tbnz|tbz)\t: 1
 * COUNT: equal: ^\t(cmpl|cmp)\t: 1
 */
extern void other(void);
void count(int *p)
{
    int x = *p;
    if (x < 0)
        return;
    if ((unsigned)x < 0xc0000000u)
        *p = x + 1;
}
void equal(int x)
{
    if (x == 3)
        if (x < 10)
            other();
}

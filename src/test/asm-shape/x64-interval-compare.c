/* Two compares of a number with constants that hold for one interval of numbers together are one compare, of the
 * number less the interval's beginning: a branch and, where a value is asked for, no setcc for each.
 *
 * Why: `n == 0 || n > 512` is in each of CPython's allocations, `x >= -5 && x < 257` where it makes an int.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O1 -O2 -O3
 * COUNT: digit: ^\t(cmpl|testl)\t: 1
 * COUNT: digit: ^\tcmpl\t\$10, : 1
 * COUNT: size: ^\t(cmpq|testq)\t: 1
 * COUNT: size: ^\tcmpq\t\$512, : 1
 * COUNT: small: ^\tcmpq\t\$262, : 1
 * COUNT: small: ^\tset: 1
 * COUNT: either: ^\tcmpl\t\$2, : 1
 * COUNT: apart: ^\t(cmpl|testl)\t: 2
 */
extern void other(void);
void digit(int c)
{
    if (c >= '0' && c <= '9')
        other();
}
int size(unsigned long n)
{
    if (n == 0)
        return 0;
    if (n > 512)
        return 0;
    other();
    return 1;
}
int small(long x)
{
    return x >= -5 && x < 257;
}
void either(int c)
{
    if (c == 4 || c == 5)
        other();
}
/* (two numbers with others between them) */
void apart(int c)
{
    if (c == 4 || c == 7)
        other();
}

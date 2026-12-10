/* -O1: a volatile read is never an arithmetic instruction's memory operand, which would read
 * b before a (x64-o0-load-operand.c folds plain reads); an atomic read is not either
 * (bench/vcc-slot-observable.py).
 *
 * Why: CodeRabbit on #1176: t * b read b first once a's load was folded into the imul.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O1
 * NO-TEXT: f: \timull\t-?\d+\(%r[bs]p\)
 * TEXT: f: \tmovl\t-?\d+\(%r[bs]p\), %e[a-z]+\n\tmovl\t-?\d+\(%r[bs]p\), %e[a-z]+\n\timull
 */
unsigned f(void)
{
    volatile unsigned a = 2, b = 3;
    unsigned t = a;
    return t * b;
}

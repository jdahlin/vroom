/* A load through any register whose one reader is an add, sub, imul or compare is that
 * reader's memory operand, at -O2 too.
 *
 * Why: SkMaskBlurFilter's scan in Skia loads and subtracts three times in each round, and
 * compares with three bounds.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O2
 * MATCH: subtract: subl\t\(%rsi\), %edi
 * MATCH: subtract_then_store: subl\t\(%rsi\), %edi
 * MATCH: multiply: imulq\t\(%rsi\), %rax
 * MATCH: field: subl\t12\(%rsi\), %edi
 * MATCH: in_loop: subl\t\(%rdi\), %eax
 */
unsigned subtract(unsigned a, const unsigned *p)
{
    return a - *p;
}

unsigned subtract_then_store(unsigned a, unsigned *p, unsigned b)
{
    a -= *p;
    *p = b;
    return a;
}

unsigned long multiply(unsigned a, const unsigned long *w)
{
    return (*w * a + 0x80000000ul) >> 32;
}

unsigned field(unsigned a, const unsigned *p)
{
    return a - p[3];
}

unsigned in_loop(unsigned *p, const unsigned *end, int step)
{
    unsigned sum = 0;
    while (p < end) {
        sum -= *p;
        *p = sum;
        p += step;
    }
    return sum;
}

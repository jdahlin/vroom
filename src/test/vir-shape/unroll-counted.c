// -O2: a small loop whose number of rounds is known only when it starts runs several at a time: a
// count down by one four rounds, whose stores are addresses off one pointer, and the rest one by
// one.  At -Os it stays.
// Why: Skia's memset64 at 768 elements, 2.2x clang's instructions, three of six in a round being
// the counter's.
// ROW: unroll-counted
// LEVEL: -O2
// STAGE: unroll-counted
// FLAGS: -fno-vectorize
// CHECK: fill: icmp.sg[te] v\d+, [34]
// CHECK: fill: ptradd v\d+, 24
// COUNT: fill: store.8: 5
// CHECK: fill: short:
void fill(unsigned long *p, unsigned long v, int n)
{
    while (n-- > 0)
        *p++ = v;
}

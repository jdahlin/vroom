/* vtest: ok 0 */
/* Leaves the floating-point unit as no test should: values on the x87 stack, another control word and rounding,
   DAZ and FTZ set.  `vtest run` calls images in its own process one after the other, so the next case starts in
   whatever this one leaves (fpu-2-start.c). */
int main(void)
{
    unsigned short control = 0x37f | 0x0c00 | 0x0003; /* round toward zero, 24-bit precision */
    unsigned int mxcsr = 0x1f80 | 0x8040 | 0x6000;    /* FTZ, DAZ, round toward zero */
    __asm__ volatile("fldcw %0" : : "m"(control));
    __asm__ volatile("ldmxcsr %0" : : "m"(mxcsr));
    __asm__ volatile("fld1; fld1; fld1; fld1; fld1; fld1");
    return 0;
}

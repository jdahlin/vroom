/* vtest: ok 0 */
/* A program starts with an empty x87 stack, control word 0x37f and MXCSR 0x1f80, as exec gives it, however the case
   before it in the same `vtest run` process ended (fpu-1-leave.c). */
int main(void)
{
    unsigned char area[512] __attribute__((aligned(16)));
    __asm__ volatile("fxsave %0" : "=m"(area));
    unsigned control = area[0] | area[1] << 8;
    unsigned tag = area[4];
    unsigned mxcsr = area[24] | area[25] << 8;
    if (control != 0x37f)
        return 1;
    if (tag != 0)
        return 2;
    if ((mxcsr & 0xffc0) != 0x1f80)
        return 3;
    return 0;
}

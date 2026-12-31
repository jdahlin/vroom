/* Arguments still in the registers they came in, at the function's first instruction: the prologue is before any
   code of theirs.  CPython's test_gdb stops there (test_pretty_print printed <optimized out>). */
/* LEVELS -O1 -O2 */
/* ENTRY put */
/* PRINT value name[0] *scale count */
long total;
__attribute__((noinline)) void note(long v)
{
    __asm__ volatile("" : : "r"(v) : "memory");
    total += v;
}
__attribute__((noinline)) void put(long value, const char *name, short *scale, int count)
{
    note(value);
    note(name[0] * (long)*scale);
    note(value + *scale + count);
}
int main(void)
{
    short scale = -3;

    put(42, "x", &scale, 5);
    return total != 42 - 'x' * 3 + 44;
}

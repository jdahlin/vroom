/* The load of an unsigned short extends as the short read from it: an int with the unsigned value
   has none there, and showed -3 */
/* LEVELS -O1 -O2 */
/* PRINT whole wide */
__attribute__((noinline)) long f(const unsigned short *p)
{
    int whole = *p;
    long wide = (short)whole;
    return wide + 1; /* STOP */
}
int main(void)
{
    unsigned short s = 65533;
    return f(&s) != -2;
}

//% xfail kind=__truncsfhf2 bug=T-own-toolchain
/* _Float16 without the processor's own instructions. */
int main(int count, char **words)
{
    (void)words;
    volatile _Float16 half = count + 0.5f;
    volatile double wide = half;
    half = wide * 2;
    return wide == 1.5 && (float)half == 3 ? 0 : 1;
}

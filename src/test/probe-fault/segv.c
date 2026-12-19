/* child of s1-acceptance (suite probe-fault): loads known values into registers and the x87 stack, then faults, so
   that the run archive's incident can be checked for them */
int main(void)
{
    long double a = 1.5L, b = 2.5L;
    volatile long double sum = a + b;
    volatile int *p = (volatile int *)8;
    (void)sum;
    *p = 1;
    return 0;
}

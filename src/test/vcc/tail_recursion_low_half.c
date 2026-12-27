/* x + (unsigned)f(n - 1) in a function of 64 bits: the low half of each call's result is added, not
   the result, so that the recursion is no loop with a sum. */
void abort(void);

__attribute__((noinline)) unsigned long sum(unsigned long n, unsigned long x)
{
    if (!n)
        return 1ul << 40;
    return x + (unsigned)sum(n - 1, x + 1);
}

__attribute__((noinline)) unsigned long mix(unsigned long n, unsigned long x)
{
    if (!n)
        return ~0ul << 4;
    return x ^ (unsigned)mix(n - 1, x + 1);
}

int main(void)
{
    if (sum(1, 5) != 5 || sum(3, 5) != 18 || mix(1, 7) != 0xfffffff7)
        abort();
    return 0;
}

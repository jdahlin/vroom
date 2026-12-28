/* x + (unsigned)f(n - 1) in a function of 64 bits: the low half of each call's result is added, not
   the result, so that the recursion is no loop with a sum. */
void abort(void);

__attribute__((noinline)) unsigned long long sum(unsigned long long n, unsigned long long x)
{
    if (!n)
        return 1ull << 40;
    return x + (unsigned)sum(n - 1, x + 1);
}

__attribute__((noinline)) unsigned long long mix(unsigned long long n, unsigned long long x)
{
    if (!n)
        return ~0ull << 4;
    return x ^ (unsigned)mix(n - 1, x + 1);
}

int main(void)
{
    if (sum(1, 5) != 5 || sum(3, 5) != 18 || mix(1, 7) != 0xfffffff7)
        abort();
    return 0;
}

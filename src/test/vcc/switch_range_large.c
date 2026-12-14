/* case ranges wider than an add/sub immediate (arm64: the width is built in a
   register other than the one holding the difference) */
__attribute__((noinline)) static int digits(long long n)
{
    switch (n) {
    case 1 ... 9: return 1;
    case 10 ... 99: return 2;
    case 100 ... 999: return 3;
    case 1000 ... 9999: return 4;
    case 10000 ... 99999: return 5;
    case 100000 ... 999999: return 6;
    }
    return 0;
}
int main(void)
{
    long long v = 1;
    for (int i = 1; i <= 6; i++, v *= 10)
        if (digits(v) != i || digits(v * 10 - 1) != i)
            return i;
    if (digits(0) || digits(1000000))
        return 7;
    return 0;
}

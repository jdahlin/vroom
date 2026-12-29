//% xfail kind=__powidf2 bug=T-own-toolchain
int main(int count, char **words)
{
    (void)words;
    volatile double base = count + 1;
    volatile float narrow = count + 2;
    return __builtin_powi(base, count + 9) == 1024 && __builtin_powif(narrow, count + 1) == 9 ? 0 : 1;
}

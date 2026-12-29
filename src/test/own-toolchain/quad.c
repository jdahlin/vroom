//% xfail kind=__divtf3 bug=T-own-toolchain
//% requires arch=x86_64
/* __float128 arithmetic is calls. */
int main(int count, char **words)
{
    (void)words;
    volatile __float128 third = (__float128)count / 3;
    __float128 whole = third * 3;
    return whole > 0.99999999999999999 && whole <= 1 && (int)(third * 6) == 2 ? 0 : 1;
}

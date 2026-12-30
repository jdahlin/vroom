/* binary128 arithmetic is calls: __float128 on x86-64, long double on arm64. */
#ifdef __aarch64__
typedef long double quad;
#else
typedef __float128 quad;
#endif
int main(int count, char **words)
{
    (void)words;
    volatile quad third = (quad)count / 3;
    quad whole = third * 3;
    return whole > 0.999999 && whole <= 1 && (int)(third * 6) == 2 ? 0 : 1;
}

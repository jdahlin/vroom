//% xfail kind=__muldc3 bug=T-own-toolchain
/* Complex multiplication and division are calls (C, Annex G). */
int main(int count, char **words)
{
    (void)words;
    volatile _Complex double a = count + 2.0i;
    volatile _Complex float b = count + 1.0fi;
    _Complex double product = a * a, quotient = product / a;
    _Complex float square = b * b;
    return __real__ product == -3 && __imag__ product == 4 && __real__ quotient == 1 &&
                   __imag__ quotient == 2 && __real__ square == 0 && __imag__ square == 2 ? 0 : 1;
}

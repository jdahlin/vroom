/* [ext:gnu_complex]: an object of complex type, copied by a return and
   read by __real__ and __imag__. */
_Complex double z;
_Complex double copy() { return z; }
int main()
{
    __real__ z = 1.5;
    __imag__ z = -2.0;
    _Complex double c = copy();
    if (__real__ c != 1.5 || __imag__ c != -2.0)
        return 1;
    return 0;
}

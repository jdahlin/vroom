/* [dcl.init], [ext:gnu_complex]: a _Complex of one part type initialized from
   a prvalue of another (a call's result, a member): the operand is evaluated
   once and both parts are converted (libstdc++'s
   complex<float>::complex(const complex<double> &)). */
int calls = 0;
_Complex double make()
{
    calls++;
    _Complex double c;
    __real__ c = 1.5;
    __imag__ c = 2.5;
    return c;
}
struct Holder {
    _Complex double v;
    _Complex double get() const
    {
        return v;
    }
};
struct Narrow {
    _Complex float v;
    Narrow(const Holder &h) : v(h.get()) {}
};
int main()
{
    _Complex float a = make();
    if (calls != 1 || __real__ a != 1.5f || __imag__ a != 2.5f)
        return 1;
    Holder h;
    __real__ h.v = 3.0;
    __imag__ h.v = 4.0;
    Narrow n(h);
    if (__real__ n.v != 3.0f || __imag__ n.v != 4.0f)
        return 2;
    _Complex double w = a;
    __real__ a = 8.0f;
    if (__real__ w != 1.5 || __imag__ w != 2.5)
        return 3;
    _Complex double x = make();
    if (calls != 2 || __real__ x != 1.5)
        return 4;
    return 0;
}

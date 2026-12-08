/* cxx-run-vflags: -fvir-cxx=only */
/* doc/PLAN-cxx-vir.md: scalar rules the direct VIR builder keeps: a bool
   compound assignment compares with zero ([conv.bool]), a parameter keeps
   its volatile ([dcl.fct]/5 drops it from the type only), double to
   unsigned long long above 2^63 */
bool add_to_bool(bool b, int n)
{
    b += n;
    return b;
}
int volatile_parameter(volatile int x)
{
    x = x + 1;
    return x;
}
unsigned long long to_unsigned(double d)
{
    return static_cast<unsigned long long>(d);
}
int main()
{
    int bad = 0;
    if (!add_to_bool(false, 256))
        bad |= 1;
    if (volatile_parameter(41) != 42)
        bad |= 2;
    if (to_unsigned(1.5e19) != 15000000000000000000ull)
        bad |= 8;
    return bad;
}

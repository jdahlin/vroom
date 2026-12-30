/* [basic.def.odr]/4: a constant whose initializer depends on the template's
   arguments is read without a capture in its instantiation */
// std: c++20
template <bool B> int f()
{
    const int c1 = B ? 100 : -100;
    const int c = c1;
    return [] { return c; }();
}
int main()
{
    return f<true>() - 100;
}

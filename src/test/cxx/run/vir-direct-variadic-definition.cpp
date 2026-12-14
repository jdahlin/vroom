// -fvir-cxx=only: a function defined with an ellipsis built directly, called
// with more arguments than it names ([dcl.fct]/2)
/* cxx-run-vflags: -fvir-cxx=only */
[[gnu::noinline]] int named(int a, double b, ...)
{
    return a + static_cast<int>(b);
}
int main()
{
    return named(40, 2.0, 1, 2.5, "x", 3, 4, 5, 6, 7, 8) != 42;
}

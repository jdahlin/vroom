// shared: the generic lambda is numbered first, called where it is; the one
// of a file that is not included does not stop that
template <typename F> __attribute__((noinline)) int called(F f)
{
    return f(1);
}
int lambdas()
{
    return called([](int i) { return i + 1; }) + [](auto i) { return i; }(2);
}

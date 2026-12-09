// [ext:clang_builtin_functions] __builtin_elementwise_sqrt of a float and a double
/* cxx-run-vflags: -fvir-cxx=only */
#ifdef __x86_64__
__attribute__((noinline)) double root(double x)
{
    return __builtin_elementwise_sqrt(x);
}
__attribute__((noinline)) float rootf(float x)
{
    return __builtin_elementwise_sqrt(x);
}

int main()
{
    return root(144.0) != 12.0 || rootf(2.25f) != 1.5f;
}
#else
int main() { return 0; }
#endif

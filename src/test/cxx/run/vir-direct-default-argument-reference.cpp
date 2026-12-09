// [dcl.fct.default]/5: a default argument that asks for its call site, bound
// to a reference parameter
/* cxx-run-vflags: -fvir-cxx=only */
struct Location {
    int line;
    static Location current(int line = __builtin_LINE())
    {
        return {line};
    }
};

__attribute__((noinline)) int
of_class(const Location &l = Location::current())
{
    return l.line;
}
__attribute__((noinline)) int of_scalar(const int &line = __builtin_LINE())
{
    return line;
}

int main()
{
    if (of_class() != __LINE__)
        return 1;
    return of_scalar() != __LINE__;
}

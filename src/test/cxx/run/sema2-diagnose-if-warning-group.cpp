/* cxx-run-flags: -std=c++20 -fsema2 -w */
/* [ext:clang_diagnose_if]: a warning's group as a fourth argument */
template <class C> struct View {
    View(const C *s, int n) __attribute__((diagnose_if(
        n != 0 && s == nullptr, "null passed" " where n is not zero", "warning",
        "nonnull")))
        : data(s), size(n)
    {
    }
    const C *data;
    int size;
};

int main()
{
    View<char> view("x", 1);
    return view.size != 1 || view.data[0] != 'x';
}

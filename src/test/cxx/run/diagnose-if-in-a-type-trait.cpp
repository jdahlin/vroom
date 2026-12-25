/* cxx-run-flags: -std=c++20 */
/* [ext:clang_diagnose_if]: the condition is no constant for a type trait's operand, which has no value */
struct View {
    const char *s;
    unsigned long n;
    constexpr View(const char *s, unsigned long n)
        __attribute__((diagnose_if(n != 0 && s == nullptr, "null", "warning")))
        : s(s), n(n)
    {
    }
};
static_assert(__is_constructible(View, const char *, unsigned long));
static_assert(__is_constructible(const View, const char *, int));
int main()
{
    return View("a", 1).n != 1;
}

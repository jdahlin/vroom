// [dcl.fct.def.general]/8, [expr.const]: __func__ and clang's
// __PRETTY_FUNCTION__ are static arrays a constant expression reads (cppgc's
// GetTypename checks its __PRETTY_FUNCTION__ prefix with __builtin_strncmp
// in a static_assert).
/* cxx-run-symbols-differ: clang emits the local static kSelfPrefix, which the static_assert odr-uses; vcc folds the assertion and emits no unused local static */

namespace cppgc::internal {
template <typename T> const char *GetTypename()
{
    static constexpr char kSelfPrefix[] =
        "const char *cppgc::internal::GetTypename() [T =";
    static_assert(__builtin_strncmp(__PRETTY_FUNCTION__, kSelfPrefix,
                                    sizeof(kSelfPrefix) - 1) == 0,
                  "The prefix must match");
    /* (kSelfPrefix odr-used at run time too, as clang emits it) */
    return __PRETTY_FUNCTION__ + sizeof(kSelfPrefix);
}
struct Widget {};
} // namespace cppgc::internal

constexpr int length(const char *s)
{
    int n = 0;
    while (s[n])
        n++;
    return n;
}

int main()
{
    const char *name = cppgc::internal::GetTypename<cppgc::internal::Widget>();
    /* "cppgc::internal::Widget]" */
    if (__builtin_strcmp(name, "cppgc::internal::Widget]") != 0)
        return 1;
    constexpr int main_length = length(__func__);
    if (main_length != 4)
        return 2;
    return 0;
}

/* [ext:clang_source_location] the builtins where written and, in a default
   argument, at the call ([dcl.fct.default]/5). */
namespace std
{
struct source_location {
    struct __impl {
        const char *_M_file_name;
        const char *_M_function_name;
        unsigned _M_line;
        unsigned _M_column;
    };
};
} // namespace std

static bool same(const char *a, const char *b)
{
    while (*a && *a == *b)
        a++, b++;
    return *a == *b;
}

static int line(int l = __builtin_LINE())
{
    return l;
}
static const char *function(const char *f = __builtin_FUNCTION())
{
    return f;
}
static const char *file(const char *f = __builtin_FILE_NAME())
{
    return f;
}
static const std::source_location::__impl *
here(const void *p = __builtin_source_location())
{
    return static_cast<const std::source_location::__impl *>(p);
}

static int caller()
{
    if (line() != __LINE__)
        return 1;
    if (!same(function(), "caller"))
        return 2;
    if (!same(file(), "vir-direct-source-location.cpp"))
        return 3;
    const std::source_location::__impl *at = here();
    if (at->_M_line != __LINE__ - 1 || !same(at->_M_function_name, "int caller()"))
        return 4;
    unsigned column = __builtin_COLUMN();
    if (column != 23 || __builtin_LINE() != __LINE__)
        return 5;
    return 0;
}

int main()
{
    return caller();
}

// [ext:clang_source_location] __builtin_source_location(): constant
// evaluation reads its line, column, file and function, and the object the
// lowering emits names the function as __PRETTY_FUNCTION__ does
#include <stdio.h>
#include <string.h>

namespace std {
class source_location {
    struct __impl {
        const char *_M_file_name;
        const char *_M_function_name;
        unsigned _M_line;
        unsigned _M_column;
    };
    const __impl *impl = nullptr;

  public:
    static constexpr source_location
    current(const __impl *p = __builtin_source_location()) noexcept
    {
        source_location l;
        l.impl = p;
        return l;
    }
    constexpr unsigned line() const { return impl->_M_line; }
    constexpr unsigned column() const { return impl->_M_column; }
    constexpr const char *file_name() const { return impl->_M_file_name; }
    constexpr const char *function_name() const
    {
        return impl->_M_function_name;
    }
};
} // namespace std

constexpr bool same(const char *a, const char *b)
{
    while (*a && *a == *b) {
        ++a;
        ++b;
    }
    return *a == *b;
}
constexpr bool named(int)
{
    return same(std::source_location::current().function_name(),
                "bool named(int)");
}

static_assert(std::source_location::current().line() == 49, "");
static_assert(std::source_location::current().column() == 15, "");
static_assert(named(0), "");

struct K {
    void m(int) const
    {
        std::source_location l = std::source_location::current();
        printf("%s %u %u\n", l.function_name(), l.line(), l.column());
    }
};

static constexpr std::source_location global = std::source_location::current();
static_assert(global.line() == 61, "");
constexpr const std::source_location *global_address = &global;

int main()
{
    constexpr std::source_location local = std::source_location::current();
    static_assert(local.line() == 67, "");
    printf("%s %u %u\n", global.function_name(), global_address->line(),
           local.line());
    std::source_location l = std::source_location::current();
    const char *slash = strrchr(l.file_name(), '/');
    printf("%s %s %u\n", slash + 1, l.function_name(), l.line());
    K().m(1);
    return 0;
}

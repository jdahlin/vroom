// [dcl.fct.default]/5, [ext:clang_source_location]: a default argument's
// source location builtins are evaluated at the call, in a constant
// expression too
#include <stdio.h>

constexpr unsigned line(unsigned l = __builtin_LINE()) { return l; }
constexpr unsigned column(unsigned c = __builtin_COLUMN()) { return c; }
constexpr unsigned inner() { return line(); }
constexpr const char *function(const char *f = __builtin_FUNCTION())
{
    return f;
}
constexpr bool same(const char *a, const char *b)
{
    while (*a && *a == *b) {
        ++a;
        ++b;
    }
    return *a == *b;
}
constexpr bool named_g() { return same(function(), "named_g"); }

struct InInit {
    unsigned l = line();
    constexpr InInit() {}
};

static_assert(line() == 28, "");
static_assert(inner() == 8, "");
static_assert(column() == 15, "");
static_assert(named_g(), "");

int main()
{
    constexpr unsigned here = line();
    constexpr InInit object;
    printf("%u %u %u %d %u\n", here, inner(), column(), named_g(), object.l);
    return 0;
}

/* [ext:clang_predefined] __PRETTY_FUNCTION__ in a lambda with a trailing
   return type, in a member of a class template (OpenTTD's SLE_* macros:
   assert inside `[](void *b, size_t) -> void *`): clang prints the
   closure's call operator as one returning auto, then the class's template
   arguments. */
#include <stddef.h>
#include <stdio.h>
#include <string.h>

template <typename T> struct Holder {
    static inline const char *(*field)(void *, size_t) =
        [](void *, size_t) -> const char * { return __PRETTY_FUNCTION__; };
    static const char *local()
    {
        auto l = []() -> const char * { return __PRETTY_FUNCTION__; };
        return l();
    }
};

static const char *plain()
{
    auto l = [](int) -> const char * { return __PRETTY_FUNCTION__; };
    return l(0);
}

int main()
{
    const char *a = Holder<int>::field(nullptr, 0);
    const char *b = Holder<long>::local();
    const char *c = plain();
    if (strcmp(a, "auto Holder<int>::(lambda)::operator()(void *, size_t) const [T = int]") != 0)
        return 1;
    if (strcmp(b, "auto Holder<long>::local()::(lambda)::operator()() const [T = long]") != 0)
        return 2;
    if (strcmp(c, "auto plain()::(lambda)::operator()(int) const") != 0)
        return 3;
    return 0;
}

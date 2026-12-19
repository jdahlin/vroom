/* cxx-run-flags: -std=c++20 */
/* [impl.clang] __PRETTY_FUNCTION__ in a generic lambda with a trailing return
   type prints "auto" and no trailing type (Boost.Cobalt's gather.hpp) */
template <class A> struct V {};

static bool same(const char *a, const char *b)
{
    while (*a && *a == *b) {
        a++;
        b++;
    }
    return *a == *b;
}

const char *g()
{
    auto m = []<typename T>(V<T> &) -> const char * {
        return __PRETTY_FUNCTION__;
    };
    V<int> v;
    return m(v);
}

int main()
{
    return same(g(), "auto g()::(lambda)::operator()(V<T> &) const [T = int]")
               ? 0
               : 1;
}

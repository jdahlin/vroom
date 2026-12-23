/* cxx-run-flags: -std=c++20 -fsema2 */
/* [ext:clang_source_location], [impl.clang]: the name of a function is whole
   however long: __PRETTY_FUNCTION__ and std::source_location's */
namespace std
{
struct source_location {
    struct __impl {
        const char *_M_file_name;
        const char *_M_function_name;
        unsigned _M_line;
        unsigned _M_column;
    };
    const __impl *made;
    static constexpr source_location
    current(const void *at = __builtin_source_location())
    {
        return {static_cast<const __impl *>(at)};
    }
    constexpr const char *function_name() const
    {
        return made->_M_function_name;
    }
};
} // namespace std

template <class... T> struct List {};
template <class T> struct Twice {
    using type = List<T, T>;
};
template <class T> using Longer = typename Twice<typename Twice<T>::type>::type;

static unsigned long length(const char *s)
{
    unsigned long n = 0;
    while (s[n])
        n++;
    return n;
}

static bool ends_with_bracket(const char *s)
{
    return s[length(s) - 1] == ']';
}

template <class T> int pretty(T)
{
    const char *name = __PRETTY_FUNCTION__;
    return length(name) > 2000 && ends_with_bracket(name) &&
           sizeof(__PRETTY_FUNCTION__) == length(name) + 1;
}

template <class T>
int located(T, std::source_location at = std::source_location::current())
{
    return length(at.function_name()) > 2000;
}

template <class T> int inside(T)
{
    std::source_location at = std::source_location::current();
    const char *name = at.function_name();
    return length(name) > 2000;
}
template <class T> int caller(T t)
{
    return located(t);
}

int main()
{
    Longer<Longer<Longer<Longer<Longer<int>>>>> type;
    return !(pretty(type) && inside(type) && caller(type));
}

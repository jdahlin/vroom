/* [ext:clang_source_location] a std::source_location made once and stored
   keeps the place where it was made, also when read in a default argument
   (whose own builtins are the call's, [dcl.fct.default]/5) */
namespace std {
struct source_location {
    struct __impl {
        const char *_M_file_name, *_M_function_name;
        unsigned _M_line, _M_column;
    };
    static consteval source_location
    current(const __impl *p = __builtin_source_location())
    {
        source_location s;
        s.p = p;
        return s;
    }
    constexpr unsigned line() const { return p->_M_line; }
    const __impl *p = nullptr;
};
} // namespace std
struct P {
    std::source_location a, b;
};
constexpr P mk()
{
    auto l = std::source_location::current();
    return {l, l};
}
constexpr std::source_location saved = std::source_location::current();
constexpr P kept = mk();
constexpr unsigned h(unsigned x = saved.line()) { return x; }
constexpr unsigned g(unsigned x = saved.line() + __builtin_LINE())
{
    return x;
}
constexpr unsigned k(unsigned x = kept.a.line() + __builtin_LINE())
{
    return x;
}
int main()
{
    static_assert(h() == 29 && g() == 29 + 42 && k() == 26 + 42);
    if (h() != 29 || g() != 29 + 43 || k() != 26 + 43)
        return 1;
    return 0;
}

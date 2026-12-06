/* [ext:clang_source_location] a std::source_location made once and stored
   keeps the place where it was made, also when read in a default argument
   (whose own builtins are the call's, [dcl.fct.default]/5); and the one
   value copied into two members is one object: the same address */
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
    static_assert(h() == 30 && g() == 30 + 43 && k() == 27 + 43);
    if (h() != 30 || g() != 30 + 44 || k() != 27 + 44)
        return 1;
    static constexpr P q = mk();
    if (q.a.p != q.b.p || kept.a.p != kept.b.p)
        return 4;
    return 0;
}

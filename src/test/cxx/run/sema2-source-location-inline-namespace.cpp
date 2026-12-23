/* cxx-run-flags: -std=c++20 -fsema2 -w */
/* [namespace.qual]/1: std::source_location found through an inline namespace,
   as libc++ declares it */
namespace std
{
inline namespace __1
{
class source_location
{
    struct __impl {
        const char *_M_file_name;
        const char *_M_function_name;
        unsigned _M_line;
        unsigned _M_column;
    };
    const __impl *ptr = nullptr;
    using builtin = decltype(__builtin_source_location());

public:
    static consteval source_location
    current(builtin p = __builtin_source_location())
    {
        source_location s;
        s.ptr = static_cast<const __impl *>(p);
        return s;
    }
    unsigned line() const
    {
        return ptr->_M_line;
    }
};
} // namespace __1
} // namespace std

unsigned line(std::source_location s = std::source_location::current())
{
    return s.line();
}
int main()
{
    unsigned expected = __LINE__ + 1;
    return line() != expected;
}

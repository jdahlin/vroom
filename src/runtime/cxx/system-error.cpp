// The categories of <system_error>.
#include <string.h>
#include <system_error>

namespace std
{
inline namespace __v1
{

error_category::~error_category() = default;
error_condition error_category::default_error_condition(int v) const noexcept
{
    return error_condition(v, *this);
}
bool error_category::equivalent(int v, const error_condition &c) const noexcept
{
    return default_error_condition(v) == c;
}
bool error_category::equivalent(const error_code &c, int v) const noexcept
{
    return *this == c.category() && c.value() == v;
}

namespace
{
// strerror_r's text: glibc's gives it, and need not use the buffer; POSIX's gives an error number
[[maybe_unused]] const char *text_of(const char *text, const char *)
{
    return text;
}
[[maybe_unused]] const char *text_of(int, const char *buffer)
{
    return buffer;
}
class errno_category : public error_category
{
    const char *name_;

  public:
    constexpr explicit errno_category(const char *name) : name_(name)
    {
    }
    const char *name() const noexcept override
    {
        return name_;
    }
    string message(int v) const override
    {
        char buffer[256] = "";
        return text_of(strerror_r(v, buffer, sizeof buffer), buffer);
    }
    // (the numbers of the system are those of POSIX)
    error_condition default_error_condition(int v) const noexcept override
    {
        return error_condition(v, generic_category());
    }
};
// never ended: an object that ends after them can still ask
template <class T> union Forever {
    T value;
    constexpr explicit Forever(const char *name) : value(name)
    {
    }
    ~Forever()
    {
    }
};
constinit Forever<errno_category> generic("generic");
constinit Forever<errno_category> system("system");
} // namespace

const error_category &generic_category() noexcept
{
    return generic.value;
}
const error_category &system_category() noexcept
{
    return system.value;
}

static string text(const char *what, const error_code &e)
{
    string s(what);
    if (!s.empty())
        s += ": ";
    return s += e.message();
}
system_error::system_error(error_code e, const string &s)
    : runtime_error(text(s.c_str(), e)), __c(e)
{
}
system_error::system_error(error_code e, const char *s)
    : runtime_error(text(s, e)), __c(e)
{
}
system_error::system_error(error_code e) : runtime_error(text("", e)), __c(e)
{
}
system_error::~system_error() noexcept = default;
void __throw_system_error(int v, const char *what)
{
    throw system_error(v, generic_category(), what);
}

} // namespace __v1
} // namespace std

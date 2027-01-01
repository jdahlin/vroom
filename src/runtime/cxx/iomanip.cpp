// put_time and get_time.
#include "utf-8.h"
#include <iomanip>
#include <time.h>
#include <wchar.h>

namespace std
{
inline namespace __v1
{

static size_t write_time(char *to, size_t n, const char *format, const tm *t)
{
    return strftime(to, n, format, t);
}
static size_t write_time(wchar_t *to, size_t n, const wchar_t *format,
                         const tm *t)
{
    return wcsftime(to, n, format, t);
}
template <class Ch, class Tr>
basic_ostream<Ch, Tr> &operator<<(basic_ostream<Ch, Tr> &o, __time_out<Ch> x)
{
    // (one more, since nothing at all and no room are both 0)
    basic_string<Ch> format(x.__f);
    format += Ch(' ');
    basic_string<Ch> text(128, Ch());
    size_t n;
    while (!(n = write_time(text.data(), text.size(), format.c_str(), x.__t)))
        text.resize(2 * text.size());
    return o.__put_text(text.data(), n - 1);
}
// as strptime reads it, of the text up to the first character that it does not want
template <class Ch, class Tr>
basic_istream<Ch, Tr> &operator>>(basic_istream<Ch, Tr> &i, __time_in<Ch> x)
{
    const typename basic_istream<Ch, Tr>::sentry ok(i, false);
    if (!ok)
        return i;
    string format, text;
    for (const Ch *p = x.__f; *p; ++p)
        format += static_cast<char>(*p);
    const typename Tr::pos_type start = i.tellg();
    for (;;) {
        const typename Tr::int_type c = i.rdbuf()->sgetc();
        if (Tr::eq_int_type(c, Tr::eof()) || text.size() == 256)
            break;
        text += static_cast<char>(Tr::to_char_type(c));
        i.rdbuf()->sbumpc();
    }
    const char *const end = strptime(text.c_str(), format.c_str(), x.__t);
    if (!end) {
        i.setstate(ios_base::failbit);
        return i;
    }
    if (*end)
        i.rdbuf()->pubseekpos(start + (end - text.c_str()), __mode_in);
    else
        i.setstate(ios_base::eofbit);
    return i;
}
template ostream &operator<<(ostream &, __time_out<char>);
template wostream &operator<<(wostream &, __time_out<wchar_t>);
template istream &operator>>(istream &, __time_in<char>);
template wistream &operator>>(wistream &, __time_in<wchar_t>);

} // namespace __v1
} // namespace std

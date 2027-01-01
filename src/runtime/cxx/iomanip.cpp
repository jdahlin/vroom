// put_time and get_time.
#include <iomanip>
#include <locale>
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
    const locale l = o.getloc();
    if (l.__find(time_put<Ch>::id)) {
        const typename basic_ostream<Ch, Tr>::sentry ok(o);
        const Ch *const end = x.__f + char_traits<Ch>::length(x.__f);
        if (ok &&
            use_facet<time_put<Ch>>(l)
                .put(ostreambuf_iterator<Ch>(o), o, o.fill(), x.__t, x.__f, end)
                .failed())
            o.setstate(ios_base::badbit);
        return o;
    }
    // (one more, since nothing at all and no room are both 0)
    basic_string<Ch> format(x.__f);
    format += Ch(' ');
    basic_string<Ch> text(128, Ch());
    size_t n;
    while (!(n = write_time(text.data(), text.size(), format.c_str(), x.__t)))
        text.resize(2 * text.size());
    return o.__put_text(text.data(), n - 1);
}
template <class Ch, class Tr>
basic_istream<Ch, Tr> &operator>>(basic_istream<Ch, Tr> &i, __time_in<Ch> x)
{
    const typename basic_istream<Ch, Tr>::sentry ok(i, false);
    if (!ok)
        return i;
    const Ch *const end = x.__f + char_traits<Ch>::length(x.__f);
    __iostate state = ios_base::goodbit;
    const locale l = i.getloc();
    if (l.__find(time_get<Ch>::id))
        use_facet<time_get<Ch>>(l).get(istreambuf_iterator<Ch>(i),
                                       istreambuf_iterator<Ch>(), i, state,
                                       x.__t, x.__f, end);
    else
        __read_time<Ch>(*i.rdbuf(), l, state, x.__t, x.__f, end);
    if (state)
        i.setstate(state);
    return i;
}
template ostream &operator<<(ostream &, __time_out<char>);
template wostream &operator<<(wostream &, __time_out<wchar_t>);
template istream &operator>>(istream &, __time_in<char>);
template wistream &operator>>(wistream &, __time_in<wchar_t>);

} // namespace __v1
} // namespace std

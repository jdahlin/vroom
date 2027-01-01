// <complex>: the text of one.
#include <complex>
#include <sstream>

namespace std
{
inline namespace __v1
{

template <class Ch>
void __put_complex(basic_ostream<Ch> &o, long double re, long double im,
                   bool is_long)
{
    basic_ostringstream<Ch> s;
    s.flags(o.flags());
    s.imbue(o.getloc());
    s.precision(o.precision());
    if (is_long)
        s << Ch('(') << re << Ch(',') << im << Ch(')');
    else
        s << Ch('(') << static_cast<double>(re) << Ch(',')
          << static_cast<double>(im) << Ch(')');
    o << s.str();
}
template void __put_complex(basic_ostream<char> &, long double, long double,
                            bool);
template void __put_complex(basic_ostream<wchar_t> &, long double, long double,
                            bool);

} // namespace __v1
} // namespace std

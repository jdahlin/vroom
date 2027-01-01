// quoted [quoted.manip], for <iomanip> and <filesystem>.  The streams are only declared: who prints has their header.
#pragma once
#include <iosfwd>
#include <string>

namespace std
{
inline namespace __v1
{

// [quoted.manip]
template <class _Ch, class _Tr> struct __quoted_out {
    basic_string_view<_Ch, _Tr> __s;
    _Ch __q, __e;
};
template <class _String, class _Ch> struct __quoted_in {
    _String &__s;
    _Ch __q, __e;
};
template <class _Ch>
__quoted_out<_Ch, char_traits<_Ch>> quoted(const _Ch *__s, _Ch __q = _Ch('"'),
                                           _Ch __e = _Ch('\\'))
{
    return {__s, __q, __e};
}
template <class _Ch, class _Tr, class _Al>
__quoted_out<_Ch, _Tr> quoted(const basic_string<_Ch, _Tr, _Al> &__s,
                              _Ch __q = _Ch('"'), _Ch __e = _Ch('\\'))
{
    return {__s, __q, __e};
}
template <class _Ch, class _Tr>
__quoted_out<_Ch, _Tr> quoted(basic_string_view<_Ch, _Tr> __s,
                              _Ch __q = _Ch('"'), _Ch __e = _Ch('\\'))
{
    return {__s, __q, __e};
}
template <class _Ch, class _Tr, class _Al>
__quoted_in<basic_string<_Ch, _Tr, _Al>, _Ch>
quoted(basic_string<_Ch, _Tr, _Al> &__s, _Ch __q = _Ch('"'),
       _Ch __e = _Ch('\\'))
{
    return {__s, __q, __e};
}
template <class _Ch, class _Tr>
basic_ostream<_Ch, _Tr> &operator<<(basic_ostream<_Ch, _Tr> &__o,
                                    const __quoted_out<_Ch, _Tr> &__x)
{
    basic_string<_Ch, _Tr> __r(1, __x.__q);
    for (_Ch __c : __x.__s) {
        if (_Tr::eq(__c, __x.__q) || _Tr::eq(__c, __x.__e))
            __r += __x.__e;
        __r += __c;
    }
    __r += __x.__q;
    return __o << __r;
}
template <class _String, class _Ch, class _Tr>
basic_ostream<_Ch, _Tr> &operator<<(basic_ostream<_Ch, _Tr> &__o,
                                    const __quoted_in<_String, _Ch> &__x)
{
    return __o << __quoted_out<_Ch, _Tr>{__x.__s, __x.__q, __x.__e};
}
template <class _String, class _Ch, class _Tr>
basic_istream<_Ch, _Tr> &operator>>(basic_istream<_Ch, _Tr> &__i,
                                    const __quoted_in<_String, _Ch> &__x)
{
    _Ch __c;
    if (!(__i >> __c))
        return __i;
    if (!_Tr::eq(__c, __x.__q)) {
        __i.unget();
        return __i >> __x.__s;
    }
    const auto __old = __i.flags(__i.flags() & ~__i.skipws);
    __x.__s.clear();
    while (__i >> __c) {
        if (_Tr::eq(__c, __x.__e))
            __i >> __c;
        else if (_Tr::eq(__c, __x.__q))
            break;
        __x.__s += __c;
    }
    __i.flags(__old);
    return __i;
}

} // namespace __v1
} // namespace std

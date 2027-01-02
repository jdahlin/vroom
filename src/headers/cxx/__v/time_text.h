// How <chrono>'s types are written [time.format].
//
// Each type becomes a __time_value, which no template parameter is part of, and libv++.a has one function that writes
// them.  Most of them are only declared here: a program that names one has its header too (<chrono>).  The formatters of <format> are in <__v/time_formatter.h>.
#pragma once
#include <__v/chrono.h>
#include <iosfwd>

namespace std
{
inline namespace __v1
{
class locale;
template <class _Ch, class _Tr, class _Al> class basic_string;
namespace chrono
{

// (<string> is there where one is made)
template <class _Ch>
using __time_string = basic_string<_Ch, char_traits<_Ch>, allocator<_Ch>>;

class day;
class month;
class year;
class weekday;
class weekday_indexed;
class weekday_last;
class month_day;
class month_day_last;
class month_weekday;
class month_weekday_last;
class year_month;
class year_month_day;
class year_month_day_last;
class year_month_weekday;
class year_month_weekday_last;
template <class _Dur> class hh_mm_ss;
class utc_clock;
class tai_clock;
class gps_clock;
struct sys_info;
struct local_info;
template <class _Dur, class _Zone> class zoned_time;

enum class __time_kind : unsigned char {
    __none,
    __day,
    __month,
    __year,
    __weekday,
    __weekday_indexed,
    __weekday_last,
    __month_day,
    __month_day_last,
    __month_weekday,
    __month_weekday_last,
    __year_month,
    __year_month_day,
    __year_month_day_last,
    __year_month_weekday,
    __year_month_weekday_last,
    __hh_mm_ss,
    __duration,
    __sys_time,
    __utc_time,
    __tai_time,
    __gps_time,
    __file_time,
    __local_time,
    __zoned_time,
    __zoned_format, // (local-time-format-t)
    __sys_info,
    __local_info
};
enum class __time_rep : unsigned char {
    __integer,
    __natural,
    __float,
    __double,
    __long_double,
    __text // (a class: as it is written)
};
struct __time_value {
    __time_kind __k;
    __time_rep __r = __time_rep::__integer;
    unsigned char __month = 0, __day = 0, __weekday = 0, __index = 0;
    int __year = 0;
    // a duration, or how long after its clock's epoch a point is: count * num / den seconds
    union {
        long __n = 0;
        unsigned long __u;
        long double __d;
    };
    const void *__text = nullptr; // of characters of the type that is written
    size_t __text_size = 0;
    long __num = 1, __den = 1;
    const void *__info = nullptr; // sys_info or local_info
    // the zone of a point
    const __time_string<char> *__abbreviation = nullptr;
    const seconds *__offset = nullptr;
};

// what a type is, for a formatter to check
template <class _Tp>
inline constexpr __time_kind __time_kind_of = __time_kind::__none;
#define _VXX_KIND(_Tp)                                                         \
    template <>                                                                \
    inline constexpr __time_kind __time_kind_of<_Tp> = __time_kind::__##_Tp;
_VXX_KIND(day)
_VXX_KIND(month)
_VXX_KIND(year)
_VXX_KIND(weekday)
_VXX_KIND(weekday_indexed)
_VXX_KIND(weekday_last)
_VXX_KIND(month_day)
_VXX_KIND(month_day_last)
_VXX_KIND(month_weekday)
_VXX_KIND(month_weekday_last)
_VXX_KIND(year_month)
_VXX_KIND(year_month_day)
_VXX_KIND(year_month_day_last)
_VXX_KIND(year_month_weekday)
_VXX_KIND(year_month_weekday_last)
_VXX_KIND(sys_info)
_VXX_KIND(local_info)
#undef _VXX_KIND
#define _VXX_KIND(_Tp)                                                         \
    template <class _Dur>                                                      \
    inline constexpr __time_kind __time_kind_of<_Tp<_Dur>> =                   \
        __time_kind::__##_Tp;
_VXX_KIND(hh_mm_ss)
_VXX_KIND(sys_time)
_VXX_KIND(file_time)
_VXX_KIND(local_time)
#undef _VXX_KIND
#define _VXX_KIND(_Tp)                                                         \
    template <class _Dur>                                                      \
    inline constexpr __time_kind                                               \
        __time_kind_of<time_point<_Tp##_clock, _Dur>> =                        \
            __time_kind::__##_Tp##_time;
_VXX_KIND(utc)
_VXX_KIND(tai)
_VXX_KIND(gps)
#undef _VXX_KIND
template <class _Rep, class _Period>
inline constexpr __time_kind __time_kind_of<duration<_Rep, _Period>> =
    __time_kind::__duration;
template <class _Dur, class _Zone>
inline constexpr __time_kind __time_kind_of<zoned_time<_Dur, _Zone>> =
    __time_kind::__zoned_time;

// [time.format]/8
template <class _Dur> struct __local_time_format {
    local_time<_Dur> __t;
    const __time_string<char> *__abbreviation;
    const seconds *__offset;
};
template <class _Dur>
inline constexpr __time_kind __time_kind_of<__local_time_format<_Dur>> =
    __time_kind::__zoned_format;
template <class _Dur>
__local_time_format<_Dur>
local_time_format(local_time<_Dur> __t,
                  const __time_string<char> *__abbreviation = nullptr,
                  const seconds *__offset = nullptr)
{
    return {__t, __abbreviation, __offset};
}

template <class _Rep, class _Period>
void __set_time(__time_value &__v, const duration<_Rep, _Period> &__d) noexcept
{
    __v.__num = _Period::num;
    __v.__den = _Period::den;
    if constexpr (__is_floating_point(_Rep)) {
        __v.__r = __is_same(__remove_cv(_Rep), float) ? __time_rep::__float
                  : __is_same(__remove_cv(_Rep), double)
                      ? __time_rep::__double
                      : __time_rep::__long_double;
        __v.__d = static_cast<long double>(__d.count());
    } else if constexpr (__is_class(_Rep)) {
        __v.__r = __time_rep::__text;
        if constexpr (__is_convertible(_Rep, long double))
            __v.__d = static_cast<long double>(__d.count());
    } else if constexpr (__is_unsigned(_Rep)) {
        __v.__r = __time_rep::__natural;
        __v.__u = static_cast<unsigned long>(__d.count());
    } else {
        __v.__n = static_cast<long>(__d.count());
    }
}
template <class _Tp> __time_value __time_value_of(const _Tp &__x)
{
    constexpr __time_kind __k = __time_kind_of<_Tp>;
    __time_value __v{__k};
    if constexpr (__k == __time_kind::__day) {
        __v.__day = static_cast<unsigned char>(unsigned(__x));
    } else if constexpr (__k == __time_kind::__month) {
        __v.__month = static_cast<unsigned char>(unsigned(__x));
    } else if constexpr (__k == __time_kind::__year) {
        __v.__year = int(__x);
    } else if constexpr (__k == __time_kind::__weekday) {
        __v.__weekday = static_cast<unsigned char>(__x.c_encoding());
    } else if constexpr (__k == __time_kind::__sys_info ||
                         __k == __time_kind::__local_info) {
        __v.__info = __builtin_addressof(__x);
        if constexpr (__k == __time_kind::__sys_info) {
            __v.__abbreviation = &__x.abbrev;
            __v.__offset = &__x.offset;
        }
    } else if constexpr (__k < __time_kind::__hh_mm_ss) {
        if constexpr (requires { __x.year(); })
            __v.__year = int(__x.year());
        if constexpr (requires { __x.month(); })
            __v.__month = static_cast<unsigned char>(unsigned(__x.month()));
        if constexpr (requires { __x.day(); })
            __v.__day = static_cast<unsigned char>(unsigned(__x.day()));
        if constexpr (requires { __x.weekday(); })
            __v.__weekday =
                static_cast<unsigned char>(__x.weekday().c_encoding());
        if constexpr (requires { __x.index(); })
            __v.__index = static_cast<unsigned char>(__x.index());
        if constexpr (requires { __x.weekday_indexed(); }) {
            __v.__weekday = static_cast<unsigned char>(
                __x.weekday_indexed().weekday().c_encoding());
            __v.__index =
                static_cast<unsigned char>(__x.weekday_indexed().index());
        }
        if constexpr (requires { __x.weekday_last(); })
            __v.__weekday = static_cast<unsigned char>(
                __x.weekday_last().weekday().c_encoding());
    } else if constexpr (__k == __time_kind::__hh_mm_ss) {
        chrono::__set_time(__v, __x.to_duration());
    } else if constexpr (__k == __time_kind::__duration) {
        chrono::__set_time(__v, __x);
    } else if constexpr (__k == __time_kind::__zoned_format) {
        chrono::__set_time(__v, __x.__t.time_since_epoch());
        __v.__abbreviation = __x.__abbreviation;
        __v.__offset = __x.__offset;
    } else if constexpr (__k == __time_kind::__file_time) {
        chrono::__set_time(__v, file_clock::to_sys(__x).time_since_epoch());
    } else {
        chrono::__set_time(__v, __x.time_since_epoch());
    }
    return __v;
}

// (i: its get_info(), which is to outlive the value)
template <class _Dur, class _Zone>
__time_value __time_value_of(const zoned_time<_Dur, _Zone> &__x,
                             const auto &__i)
{
    __time_value __v{__time_kind::__zoned_time};
    chrono::__set_time(__v, __x.get_local_time().time_since_epoch());
    __v.__abbreviation = &__i.abbrev;
    __v.__offset = &__i.offset;
    return __v;
}

// ---- in libv++.a, for char and wchar_t ----

// A value as chrono-specs say.  Without any (b == e): as it is written to a stream.  precision: of a duration that is written so
template <class _Ch>
__time_string<_Ch> __time_text(const __time_value &, const _Ch *__b,
                               const _Ch *__e, const locale &,
                               int __precision = 6);
// a duration, with the flags of a stream [time.duration.io]
template <class _Ch>
__time_string<_Ch> __duration_text(const __time_value &, const ios_base &);

template <class _Tp>
concept __streamed_time = (__time_kind_of<_Tp> > __time_kind::__duration ||
                           (__time_kind_of<_Tp> != __time_kind::__none &&
                            __time_kind_of<_Tp> < __time_kind::__duration)) &&
                          __time_kind_of<_Tp> != __time_kind::__zoned_format;
// (all of them but duration)
template <class _Ch, class _Tr, __streamed_time _Tp>
basic_ostream<_Ch, _Tr> &operator<<(basic_ostream<_Ch, _Tr> &__o,
                                    const _Tp &__x)
{
    const _Ch *const __none = nullptr;
    if constexpr (__time_kind_of<_Tp> == __time_kind::__zoned_time) {
        const auto __i = __x.get_info();
        return __o << chrono::__time_text(chrono::__time_value_of(__x, __i),
                                          __none, __none, __o.getloc())
                          .c_str();
    } else {
        return __o << chrono::__time_text(chrono::__time_value_of(__x), __none,
                                          __none, __o.getloc())
                          .c_str();
    }
}
template <class _Ch, class _Tr, class _Rep, class _Period>
basic_ostream<_Ch, _Tr> &operator<<(basic_ostream<_Ch, _Tr> &__o,
                                    const duration<_Rep, _Period> &__d)
{
    if constexpr (__is_class(_Rep)) {
        basic_ostringstream<_Ch, _Tr> __s;
        __s.flags(__o.flags());
        __s.imbue(__o.getloc());
        __s.precision(__o.precision());
        const _Ch __unit[] = {'%', 'q'};
        __s << __d.count()
            << chrono::__time_text(chrono::__time_value_of(__d), __unit,
                                   __unit + 2, __o.getloc())
                   .c_str();
        return __o << __s.str();
    } else {
        return __o << chrono::__duration_text<_Ch>(chrono::__time_value_of(__d),
                                                   __o)
                          .c_str();
    }
}

} // namespace chrono
} // namespace __v1
} // namespace std

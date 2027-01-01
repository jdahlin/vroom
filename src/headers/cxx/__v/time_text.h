// How <chrono>'s types are written [time.format], and read [time.parse].
//
// Each type becomes a __time_value, which no template parameter is part of, and libv++.a has one function that writes
// them and one that reads them.  The formatters of <format> are in <__v/time_formatter.h>.
#pragma once
#include <__v/locale.h>
#include <__v/time_zone.h>
#include <iosfwd>

namespace std
{
inline namespace __v1
{
namespace chrono
{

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
    const string *__abbreviation = nullptr;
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
_VXX_KIND(utc_time)
_VXX_KIND(tai_time)
_VXX_KIND(gps_time)
_VXX_KIND(file_time)
_VXX_KIND(local_time)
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
    const string *__abbreviation;
    const seconds *__offset;
};
template <class _Dur>
inline constexpr __time_kind __time_kind_of<__local_time_format<_Dur>> =
    __time_kind::__zoned_format;
template <class _Dur>
__local_time_format<_Dur>
local_time_format(local_time<_Dur> __t, const string *__abbreviation = nullptr,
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
                             const sys_info &__i)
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
basic_string<_Ch> __time_text(const __time_value &, const _Ch *__b,
                              const _Ch *__e, const locale &,
                              int __precision = 6);
// a duration, with the flags of a stream [time.duration.io]
template <class _Ch>
basic_string<_Ch> __duration_text(const __time_value &, const ios_base &);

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
        const sys_info __i = __x.get_info();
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

// ---- reading ----

// what a format found in a stream
struct __time_read {
    int __year;
    unsigned char __month, __day, __weekday;
    long __seconds;  // of a duration, or since the epoch of the point's clock
    long __fraction; // in units of the precision
};
template <class _Tp>
concept __parsed_time = __time_kind_of<_Tp> == __time_kind::__day ||
                        __time_kind_of<_Tp> == __time_kind::__month ||
                        __time_kind_of<_Tp> == __time_kind::__year ||
                        __time_kind_of<_Tp> == __time_kind::__weekday ||
                        __time_kind_of<_Tp> == __time_kind::__month_day ||
                        __time_kind_of<_Tp> == __time_kind::__year_month ||
                        __time_kind_of<_Tp> == __time_kind::__year_month_day ||
                        (__time_kind_of<_Tp> >= __time_kind::__duration &&
                         __time_kind_of<_Tp> <= __time_kind::__local_time);
// in libv++.a; digits: of the fraction of a second.  False, with the stream's failbit, when there is no such time
template <class _Ch>
bool __read_time_value(basic_istream<_Ch> &, const _Ch *__format, __time_kind,
                       unsigned __digits, __time_read &,
                       basic_string<_Ch> *__abbreviation, minutes *__offset);

template <class _Dur> _Dur __read_duration(const __time_read &__r)
{
    using _Precision = typename hh_mm_ss<_Dur>::precision;
    const auto __d =
        seconds(__r.__seconds) +
        duration<long, typename _Precision::period>(__r.__fraction);
    if constexpr (treat_as_floating_point_v<typename _Dur::rep>)
        return __d;
    else
        return chrono::floor<_Dur>(__d);
}
template <class _Ch, class _Tr, __parsed_time _Tp, class _Al = allocator<_Ch>>
basic_istream<_Ch, _Tr> &
from_stream(basic_istream<_Ch, _Tr> &__i, const _Ch *__format, _Tp &__x,
            basic_string<_Ch, _Tr, _Al> *__abbreviation = nullptr,
            minutes *__offset = nullptr)
{
    constexpr __time_kind __k = __time_kind_of<_Tp>;
    constexpr unsigned __digits = [] {
        if constexpr (__k == __time_kind::__duration)
            return hh_mm_ss<_Tp>::fractional_width;
        else if constexpr (__k > __time_kind::__duration)
            return hh_mm_ss<typename _Tp::duration>::fractional_width;
        else
            return 0u;
    }();
    __time_read __r{};
    basic_string<_Ch> __name;
    if (!chrono::__read_time_value(__i, __format, __k, __digits, __r,
                                   __abbreviation ? &__name : nullptr,
                                   __offset))
        return __i;
    if (__abbreviation)
        __abbreviation->assign(__name.data(), __name.size());
    if constexpr (__k == __time_kind::__day)
        __x = day(__r.__day);
    else if constexpr (__k == __time_kind::__month)
        __x = month(__r.__month);
    else if constexpr (__k == __time_kind::__year)
        __x = year(__r.__year);
    else if constexpr (__k == __time_kind::__weekday)
        __x = weekday(static_cast<unsigned>(__r.__weekday));
    else if constexpr (__k == __time_kind::__month_day)
        __x = month(__r.__month) / day(__r.__day);
    else if constexpr (__k == __time_kind::__year_month)
        __x = year(__r.__year) / month(__r.__month);
    else if constexpr (__k == __time_kind::__year_month_day)
        __x = year(__r.__year) / month(__r.__month) / day(__r.__day);
    else if constexpr (__k == __time_kind::__duration)
        __x = chrono::__read_duration<_Tp>(__r);
    else if constexpr (__k == __time_kind::__file_time)
        __x = file_clock::from_sys(sys_time<typename _Tp::duration>(
            chrono::__read_duration<typename _Tp::duration>(__r)));
    else
        __x = _Tp(chrono::__read_duration<typename _Tp::duration>(__r));
    return __i;
}

// [time.parse]/2-9
template <class _Ch, class _Tr, class _Al, class _Tp> struct __time_parsing {
    const _Ch *__f;
    _Tp &__x;
    basic_string<_Ch, _Tr, _Al> *__abbreviation;
    minutes *__offset;
    friend basic_istream<_Ch, _Tr> &operator>>(basic_istream<_Ch, _Tr> &__i,
                                               const __time_parsing &__p)
    {
        if (__p.__offset)
            from_stream(__i, __p.__f, __p.__x, __p.__abbreviation,
                        __p.__offset);
        else if (__p.__abbreviation)
            from_stream(__i, __p.__f, __p.__x, __p.__abbreviation);
        else
            from_stream(__i, __p.__f, __p.__x);
        return __i;
    }
};
template <class _Ch, class _Tr, class _Tp, class... _Rest>
concept __time_parses =
    requires(basic_istream<_Ch, _Tr> &__i, const _Ch *__f, _Tp &__x,
             _Rest... __r) { from_stream(__i, __f, __x, __r...); };
template <class _Ch, class _Tr, class _Al, class _Tp>
    requires __time_parses<_Ch, _Tr, _Tp>
[[nodiscard]] auto parse(const basic_string<_Ch, _Tr, _Al> &__f, _Tp &__x)
{
    return __time_parsing<_Ch, _Tr, _Al, _Tp>{__f.c_str(), __x, nullptr,
                                              nullptr};
}
template <class _Ch, class _Tr, class _Al, class _Tp>
    requires __time_parses<_Ch, _Tr, _Tp, basic_string<_Ch, _Tr, _Al> *>
[[nodiscard]] auto parse(const basic_string<_Ch, _Tr, _Al> &__f, _Tp &__x,
                         basic_string<_Ch, _Tr, _Al> &__abbreviation)
{
    return __time_parsing<_Ch, _Tr, _Al, _Tp>{
        __f.c_str(), __x, __builtin_addressof(__abbreviation), nullptr};
}
template <class _Ch, class _Tr, class _Al, class _Tp>
    requires __time_parses<_Ch, _Tr, _Tp, basic_string<_Ch, _Tr, _Al> *,
                           minutes *>
[[nodiscard]] auto parse(const basic_string<_Ch, _Tr, _Al> &__f, _Tp &__x,
                         minutes &__offset)
{
    return __time_parsing<_Ch, _Tr, _Al, _Tp>{__f.c_str(), __x, nullptr,
                                              &__offset};
}
template <class _Ch, class _Tr, class _Al, class _Tp>
    requires __time_parses<_Ch, _Tr, _Tp, basic_string<_Ch, _Tr, _Al> *,
                           minutes *>
[[nodiscard]] auto parse(const basic_string<_Ch, _Tr, _Al> &__f, _Tp &__x,
                         basic_string<_Ch, _Tr, _Al> &__abbreviation,
                         minutes &__offset)
{
    return __time_parsing<_Ch, _Tr, _Al, _Tp>{
        __f.c_str(), __x, __builtin_addressof(__abbreviation), &__offset};
}
// (LWG 3554: and with a pointer)
template <class _Ch, class _Tp>
    requires __time_parses<_Ch, char_traits<_Ch>, _Tp>
[[nodiscard]] auto parse(const _Ch *__f, _Tp &__x)
{
    return __time_parsing<_Ch, char_traits<_Ch>, allocator<_Ch>, _Tp>{
        __f, __x, nullptr, nullptr};
}
template <class _Ch, class _Tr, class _Al, class _Tp>
    requires __time_parses<_Ch, _Tr, _Tp, basic_string<_Ch, _Tr, _Al> *>
[[nodiscard]] auto parse(const _Ch *__f, _Tp &__x,
                         basic_string<_Ch, _Tr, _Al> &__abbreviation)
{
    return __time_parsing<_Ch, _Tr, _Al, _Tp>{
        __f, __x, __builtin_addressof(__abbreviation), nullptr};
}
template <class _Ch, class _Tp>
    requires __time_parses<_Ch, char_traits<_Ch>, _Tp, basic_string<_Ch> *,
                           minutes *>
[[nodiscard]] auto parse(const _Ch *__f, _Tp &__x, minutes &__offset)
{
    return __time_parsing<_Ch, char_traits<_Ch>, allocator<_Ch>, _Tp>{
        __f, __x, nullptr, &__offset};
}
template <class _Ch, class _Tr, class _Al, class _Tp>
    requires __time_parses<_Ch, _Tr, _Tp, basic_string<_Ch, _Tr, _Al> *,
                           minutes *>
[[nodiscard]] auto parse(const _Ch *__f, _Tp &__x,
                         basic_string<_Ch, _Tr, _Al> &__abbreviation,
                         minutes &__offset)
{
    return __time_parsing<_Ch, _Tr, _Al, _Tp>{
        __f, __x, __builtin_addressof(__abbreviation), &__offset};
}

} // namespace chrono
} // namespace __v1
} // namespace std

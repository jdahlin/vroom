// How <chrono>'s types are read [time.parse]: what was read is a __time_read, which one function of libv++.a makes.
#pragma once
#include <__v/calendar.h>
#include <__v/time_text.h>
#include <string>

namespace std
{
inline namespace __v1
{
namespace chrono
{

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

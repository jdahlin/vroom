// The formatters of <chrono>'s types [time.format]: with <chrono> when <format> is there, and with <format> when <chrono> is.
#pragma once

namespace std
{
inline namespace __v1
{
namespace chrono
{

// what a type has: these, and what is made of them
struct __time_has {
    static constexpr unsigned __year = 1, __month = 2, __day = 4, __weekday = 8,
                              __date = 31, __time = 32, __count = 64,
                              __zone = 128;
};
constexpr unsigned __time_parts(__time_kind __k) noexcept
{
    using _Has = __time_has;
    switch (__k) {
    case __time_kind::__day:
        return _Has::__day;
    case __time_kind::__month:
    case __time_kind::__month_day_last:
        return _Has::__month;
    case __time_kind::__year:
        return _Has::__year;
    case __time_kind::__weekday:
    case __time_kind::__weekday_indexed:
    case __time_kind::__weekday_last:
        return _Has::__weekday;
    case __time_kind::__month_day:
        return _Has::__month | _Has::__day;
    case __time_kind::__month_weekday:
    case __time_kind::__month_weekday_last:
        return _Has::__month | _Has::__weekday;
    case __time_kind::__year_month:
        return _Has::__year | _Has::__month;
    case __time_kind::__year_month_day:
    case __time_kind::__year_month_day_last:
    case __time_kind::__year_month_weekday:
    case __time_kind::__year_month_weekday_last:
        return _Has::__date;
    case __time_kind::__hh_mm_ss:
        return _Has::__time;
    case __time_kind::__duration:
        return _Has::__time | _Has::__count;
    case __time_kind::__local_time:
        return _Has::__date | _Has::__time;
    case __time_kind::__sys_info:
        return _Has::__zone;
    case __time_kind::__local_info:
    case __time_kind::__none:
        return 0;
    default:
        return _Has::__date | _Has::__time | _Has::__zone;
    }
}
// what a conversion is of; ~0: there is none such.  modifier: E, O or 0
constexpr unsigned __time_needs(char __c, char __modifier) noexcept
{
    using _Has = __time_has;
    const char *__with = __modifier == 'E' ? "cCxXyYz" : "deHImMSuUVwWyz";
    while (__modifier && *__with != __c)
        if (!*__with++)
            return ~0u;
    switch (__c) {
    case '%':
    case 'n':
    case 't':
        return 0;
    case 'a':
    case 'A':
    case 'u':
    case 'w':
        return _Has::__weekday;
    case 'b':
    case 'B':
    case 'h':
    case 'm':
        return _Has::__month;
    case 'C':
    case 'y':
    case 'Y':
        return _Has::__year;
    case 'd':
    case 'e':
        return _Has::__day;
    case 'D':
    case 'F':
    case 'g':
    case 'G':
    case 'U':
    case 'V':
    case 'W':
    case 'x':
    case 'j': // (or a duration)
        return _Has::__date;
    case 'c':
        return _Has::__date | _Has::__time;
    case 'H':
    case 'I':
    case 'M':
    case 'p':
    case 'r':
    case 'R':
    case 'S':
    case 'T':
    case 'X':
        return _Has::__time;
    case 'q':
    case 'Q':
        return _Has::__count;
    case 'z':
    case 'Z':
        return _Has::__zone;
    default:
        return ~0u;
    }
}
template <class _Ch>
constexpr const _Ch *__time_parse(basic_format_parse_context<_Ch> &__c,
                                  __format_spec &__s, bool __fraction)
{
    const _Ch *__b = __c.begin();
    const _Ch *const __e = __c.end();
    __s = __format_spec();
    if (__b != __e) {
        char32_t __fill = 0;
        const int __n = __v1::__format_decode(__b, __e, __fill);
        if (__n && __n < __e - __b && *__b != '}' &&
            __v1::__format_aligns(static_cast<int>(__b[__n]))) {
            if (__fill == '{')
                __v1::__throw_format_error("a format string cannot fill with "
                                           "{");
            __s.__fill = __fill;
            __s.__align = static_cast<char>(__b[__n]);
            __b += __n + 1;
        } else if (__v1::__format_aligns(static_cast<int>(*__b))) {
            __s.__align = static_cast<char>(*__b++);
        }
    }
    if (__b != __e && ((*__b >= '1' && *__b <= '9') || *__b == '{'))
        __b = __v1::__format_size(__b, __e, __c, __s.__width, __s.__width_arg);
    if (__b != __e && *__b == '.' && __fraction) {
        if (++__b == __e || ((*__b < '0' || *__b > '9') && *__b != '{'))
            __v1::__throw_format_error("a precision in a format string has no "
                                       "number");
        __b = __v1::__format_size(__b, __e, __c, __s.__precision,
                                  __s.__precision_arg);
    }
    if (__b != __e && *__b == 'L') {
        __s.__local = true;
        ++__b;
    }
    if (__b != __e && *__b != '}' && *__b != '%')
        __v1::__throw_format_error("the chrono-specs of a format string begin "
                                   "with %");
    return __b;
}
// from the first % to the }
template <class _Ch>
constexpr const _Ch *__time_check(const _Ch *__b, const _Ch *__e,
                                  __time_kind __k)
{
    const unsigned __has = chrono::__time_parts(__k);
    for (; __b != __e && *__b != '}'; ++__b) {
        if (*__b == '{')
            __v1::__throw_format_error("the chrono-specs of a format string "
                                       "have a {");
        if (*__b != '%')
            continue;
        char __modifier = 0;
        if (++__b != __e && (*__b == 'E' || *__b == 'O'))
            __modifier = static_cast<char>(*__b++);
        if (__b == __e)
            __v1::__throw_format_error("a % in a format string has nothing "
                                       "after it");
        const unsigned __needs =
            *__b > 0 && *__b < 0x7f
                ? chrono::__time_needs(static_cast<char>(*__b), __modifier)
                : ~0u;
        if (__needs == ~0u)
            __v1::__throw_format_error("no conversion of a time is this "
                                       "[time.format]");
        if ((__needs & ~__has) &&
            !(*__b == 'j' && __k == __time_kind::__duration))
            __v1::__throw_format_error("the argument of a format string does "
                                       "not have what a conversion writes");
    }
    return __b;
}
// the text in its field
template <class _Ch>
void __time_put(__format_sink<_Ch> &, const __time_value &,
                const __format_spec &, const _Ch *__b, const _Ch *__e,
                const __format_value<_Ch> *__args, size_t, const locale *);

} // namespace chrono

template <class _Tp, class _Ch>
    requires(chrono::__time_kind_of<_Tp> != chrono::__time_kind::__none &&
             (__is_same(_Ch, char) || __is_same(_Ch, wchar_t)))
struct formatter<_Tp, _Ch> {
    __format_spec __s;
    const _Ch *__b = nullptr;
    const _Ch *__e = nullptr;

    constexpr const _Ch *parse(basic_format_parse_context<_Ch> &__c)
    {
        constexpr chrono::__time_kind __k = chrono::__time_kind_of<_Tp>;
        bool __fraction = false;
        if constexpr (__k == chrono::__time_kind::__duration)
            __fraction = chrono::treat_as_floating_point_v<typename _Tp::rep>;
        __b = chrono::__time_parse(__c, __s, __fraction);
        return __e = chrono::__time_check(__b, __c.end(), __k);
    }
    template <class _Out>
    _Out format(const _Tp &__x, basic_format_context<_Out, _Ch> &__c) const
    {
        constexpr chrono::__time_kind __k = chrono::__time_kind_of<_Tp>;
        if constexpr (__k == chrono::__time_kind::__zoned_time) {
            const chrono::sys_info __i = __x.get_info();
            return __put(chrono::__time_value_of(__x, __i), __c);
        } else {
            chrono::__time_value __v = chrono::__time_value_of(__x);
            if constexpr (__k == chrono::__time_kind::__duration) {
                if constexpr (__is_class(typename _Tp::rep)) {
                    const _Ch __f[] = {'{', '}'};
                    const auto __n = __x.count();
                    const basic_string<_Ch> __t = __v1::vformat(
                        basic_string_view<_Ch>(__f, 2),
                        __v1::make_format_args<
                            basic_format_context<__format_out<_Ch>, _Ch>>(__n));
                    __v.__text = __t.data();
                    __v.__text_size = __t.size();
                    return __put(__v, __c);
                }
            }
            return __put(__v, __c);
        }
    }

  private:
    template <class _Out>
    _Out __put(const chrono::__time_value &__v,
               basic_format_context<_Out, _Ch> &__c) const
    {
        if constexpr (__is_same(_Out, __format_out<_Ch>)) {
            _Out __o = __c.out();
            chrono::__time_put(*__o.__s, __v, __s, __b, __e, __c.__args().__a,
                               __c.__args().__n, __c.__locale());
            return __o;
        } else {
            __format_sink_to<_Out, _Ch> __o(__c.out());
            chrono::__time_put(__o, __v, __s, __b, __e, __c.__args().__a,
                               __c.__args().__n, __c.__locale());
            __o.__empty();
            return static_cast<_Out &&>(__o.__o);
        }
    }
};

} // namespace __v1
} // namespace std

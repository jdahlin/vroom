// <ratio> and <chrono> [ratio.syn], [time.syn].
//
// Not here yet: calendars, time zones and their formats (C++20).
#pragma once
#include <__v/base.h>
#include <limits>
#include <__v/hash.h>

namespace std
{
inline namespace __v1
{

constexpr long __common_divisor(long __a, long __b) noexcept
{
    __a = __a < 0 ? -__a : __a;
    __b = __b < 0 ? -__b : __b;
    while (__b) {
        const long __c = __a % __b;
        __a = __b;
        __b = __c;
    }
    return __a;
}

// [ratio.ratio]
template <long __n, long __d = 1> struct ratio {
    static_assert(__d != 0, "the denominator is not 0");
    static constexpr long num =
        (__d < 0 ? -1 : 1) * (__n / __v1::__common_divisor(__n, __d));
    static constexpr long den =
        (__d < 0 ? -1 : 1) * (__d / __v1::__common_divisor(__n, __d));
    using type = ratio<num, den>;
};
// [ratio.arithmetic]: each product is of numbers that have no common divisor left
template <long __n1, long __d1, long __n2, long __d2>
using __ratio_product =
    typename ratio<(__n1 / __v1::__common_divisor(__n1, __d2)) *
                       (__n2 / __v1::__common_divisor(__n2, __d1)),
                   (__d1 / __v1::__common_divisor(__n2, __d1)) *
                       (__d2 / __v1::__common_divisor(__n1, __d2))>::type;
template <class _R1, class _R2>
using ratio_multiply = __ratio_product<_R1::num, _R1::den, _R2::num, _R2::den>;
template <class _R1, class _R2>
using ratio_divide = __ratio_product<_R1::num, _R1::den, _R2::den, _R2::num>;
template <class _R1, class _R2>
using ratio_add = typename ratio<
    _R1::num *(_R2::den / __v1::__common_divisor(_R1::den, _R2::den)) +
        _R2::num *(_R1::den / __v1::__common_divisor(_R1::den, _R2::den)),
    _R1::den / __v1::__common_divisor(_R1::den, _R2::den) * _R2::den>::type;
template <class _R1, class _R2>
using ratio_subtract = ratio_add<_R1, ratio<-_R2::num, _R2::den>>;
template <class _R1, class _R2>
inline constexpr bool ratio_equal_v =
    _R1::num == _R2::num && _R1::den == _R2::den;
template <class _R1, class _R2>
inline constexpr bool ratio_less_v =
    static_cast<__int128>(_R1::num) * _R2::den <
    static_cast<__int128>(_R2::num) * _R1::den;
template <class _R1, class _R2>
inline constexpr bool ratio_not_equal_v = !ratio_equal_v<_R1, _R2>;
template <class _R1, class _R2>
inline constexpr bool ratio_less_equal_v = !ratio_less_v<_R2, _R1>;
template <class _R1, class _R2>
inline constexpr bool ratio_greater_v = ratio_less_v<_R2, _R1>;
template <class _R1, class _R2>
inline constexpr bool ratio_greater_equal_v = !ratio_less_v<_R1, _R2>;
#define _VXX_RATIO(__name)                                                     \
    template <class _R1, class _R2>                                            \
    struct __name : bool_constant<__name##_v<_R1, _R2>> {};
_VXX_RATIO(ratio_equal)
_VXX_RATIO(ratio_not_equal)
_VXX_RATIO(ratio_less)
_VXX_RATIO(ratio_less_equal)
_VXX_RATIO(ratio_greater)
_VXX_RATIO(ratio_greater_equal)
#undef _VXX_RATIO

using atto = ratio<1, 1000000000000000000>;
using femto = ratio<1, 1000000000000000>;
using pico = ratio<1, 1000000000000>;
using nano = ratio<1, 1000000000>;
using micro = ratio<1, 1000000>;
using milli = ratio<1, 1000>;
using centi = ratio<1, 100>;
using deci = ratio<1, 10>;
using deca = ratio<10>;
using hecto = ratio<100>;
using kilo = ratio<1000>;
using mega = ratio<1000000>;
using giga = ratio<1000000000>;
using tera = ratio<1000000000000>;
using peta = ratio<1000000000000000>;
using exa = ratio<1000000000000000000>;

namespace chrono
{

template <class _Rep, class _Period = ratio<1>> class duration;
template <class _Clock, class _Dur = typename _Clock::duration>
class time_point;
template <class _Tp> inline constexpr bool __is_duration = false;
template <class _Rep, class _Period>
inline constexpr bool __is_duration<duration<_Rep, _Period>> = true;

template <class _Rep>
struct treat_as_floating_point : is_floating_point<_Rep> {};
template <class _Rep>
inline constexpr bool treat_as_floating_point_v =
    treat_as_floating_point<_Rep>::value;
template <class _Rep> struct duration_values {
    static constexpr _Rep zero() noexcept
    {
        return _Rep(0);
    }
    static constexpr _Rep min() noexcept
    {
        return numeric_limits<_Rep>::lowest();
    }
    static constexpr _Rep max() noexcept
    {
        return numeric_limits<_Rep>::max();
    }
};

// the period that two have in common [time.traits.specializations]/1
template <class _P1, class _P2>
using __common_period =
    ratio<__v1::__common_divisor(_P1::num, _P2::num),
          _P1::den / __v1::__common_divisor(_P1::den, _P2::den) * _P2::den>;

// [time.duration.cast]
template <class _To, class _Rep, class _Period>
constexpr enable_if_t<__is_duration<_To>, _To>
duration_cast(const duration<_Rep, _Period> &__d)
{
    using _Out = typename _To::rep;
    if constexpr (__is_same(_Period, typename _To::period)) {
        return _To(static_cast<_Out>(__d.count()));
    } else {
        using _Factor = ratio_divide<_Period, typename _To::period>;
        using _Wide = common_type_t<_Out, _Rep, long>;
        if constexpr (_Factor::den == 1)
            return _To(static_cast<_Out>(static_cast<_Wide>(__d.count()) *
                                         static_cast<_Wide>(_Factor::num)));
        else if constexpr (_Factor::num == 1)
            return _To(static_cast<_Out>(static_cast<_Wide>(__d.count()) /
                                         static_cast<_Wide>(_Factor::den)));
        else
            return _To(static_cast<_Out>(static_cast<_Wide>(__d.count()) *
                                         static_cast<_Wide>(_Factor::num) /
                                         static_cast<_Wide>(_Factor::den)));
    }
}

// [time.duration]
template <class _Rep, class _Period> class duration
{
    static_assert(!__is_duration<_Rep>, "a duration counts numbers");
    static_assert(_Period::num > 0, "a period is positive");
    _Rep __r;

  public:
    using rep = _Rep;
    using period = typename _Period::type;

    constexpr duration() = default;
    template <class _Rep2, enable_if_t<__is_convertible(const _Rep2 &, _Rep) &&
                                           (treat_as_floating_point_v<_Rep> ||
                                            !treat_as_floating_point_v<_Rep2>),
                                       int> = 0>
    constexpr explicit duration(const _Rep2 &__x) : __r(static_cast<_Rep>(__x))
    {
    }
    template <
        class _Rep2, class _Period2,
        enable_if_t<__is_convertible(const _Rep2 &, _Rep) &&
                        (treat_as_floating_point_v<_Rep> ||
                         (ratio_divide<_Period2, typename _Period::type>::den ==
                              1 &&
                          !treat_as_floating_point_v<_Rep2>)),
                    int> = 0>
    constexpr duration(const duration<_Rep2, _Period2> &__d)
        : __r(chrono::duration_cast<duration>(__d).count())
    {
    }
    duration(const duration &) = default;
    duration &operator=(const duration &) = default;
    constexpr _Rep count() const
    {
        return __r;
    }
    constexpr duration<common_type_t<_Rep>, period> operator+() const
    {
        return duration<common_type_t<_Rep>, period>(*this);
    }
    constexpr duration<common_type_t<_Rep>, period> operator-() const
    {
        return duration<common_type_t<_Rep>, period>(-__r);
    }
    constexpr duration &operator++()
    {
        ++__r;
        return *this;
    }
    constexpr duration operator++(int)
    {
        return duration(__r++);
    }
    constexpr duration &operator--()
    {
        --__r;
        return *this;
    }
    constexpr duration operator--(int)
    {
        return duration(__r--);
    }
    constexpr duration &operator+=(const duration &__d)
    {
        __r += __d.__r;
        return *this;
    }
    constexpr duration &operator-=(const duration &__d)
    {
        __r -= __d.__r;
        return *this;
    }
    constexpr duration &operator*=(const _Rep &__x)
    {
        __r *= __x;
        return *this;
    }
    constexpr duration &operator/=(const _Rep &__x)
    {
        __r /= __x;
        return *this;
    }
    constexpr duration &operator%=(const _Rep &__x)
    {
        __r %= __x;
        return *this;
    }
    constexpr duration &operator%=(const duration &__d)
    {
        __r %= __d.__r;
        return *this;
    }
    static constexpr duration zero() noexcept
    {
        return duration(duration_values<_Rep>::zero());
    }
    static constexpr duration min() noexcept
    {
        return duration(duration_values<_Rep>::min());
    }
    static constexpr duration max() noexcept
    {
        return duration(duration_values<_Rep>::max());
    }
};
} // namespace chrono

template <class _R1, class _P1, class _R2, class _P2>
struct common_type<chrono::duration<_R1, _P1>, chrono::duration<_R2, _P2>> {
    using type =
        chrono::duration<common_type_t<_R1, _R2>,
                         typename chrono::__common_period<
                             typename _P1::type, typename _P2::type>::type>;
};
template <class _Clock, class _D1, class _D2>
struct common_type<chrono::time_point<_Clock, _D1>,
                   chrono::time_point<_Clock, _D2>> {
    using type = chrono::time_point<_Clock, common_type_t<_D1, _D2>>;
};

namespace chrono
{

// [time.duration.nonmember], [time.duration.comparisons]
#define _VXX_ARITHMETIC(__op)                                                  \
    template <class _R1, class _P1, class _R2, class _P2>                      \
    constexpr common_type_t<duration<_R1, _P1>, duration<_R2, _P2>>            \
    operator __op(const duration<_R1, _P1> &__x,                               \
                  const duration<_R2, _P2> &__y)                               \
    {                                                                          \
        using _Cd = common_type_t<duration<_R1, _P1>, duration<_R2, _P2>>;     \
        return _Cd(_Cd(__x).count() __op _Cd(__y).count());                    \
    }
_VXX_ARITHMETIC(+)
_VXX_ARITHMETIC(-)
_VXX_ARITHMETIC(%)
#undef _VXX_ARITHMETIC
#define _VXX_COMPARE(__op)                                                     \
    template <class _R1, class _P1, class _R2, class _P2>                      \
    constexpr bool operator __op(const duration<_R1, _P1> &__x,                \
                                 const duration<_R2, _P2> &__y)                \
    {                                                                          \
        using _Cd = common_type_t<duration<_R1, _P1>, duration<_R2, _P2>>;     \
        return _Cd(__x).count() __op _Cd(__y).count();                         \
    }                                                                          \
    template <class _Clock, class _D1, class _D2>                              \
    constexpr bool operator __op(const time_point<_Clock, _D1> &__x,           \
                                 const time_point<_Clock, _D2> &__y)           \
    {                                                                          \
        return __x.time_since_epoch() __op __y.time_since_epoch();             \
    }
_VXX_COMPARE(==)
_VXX_COMPARE(<)
_VXX_COMPARE(>)
_VXX_COMPARE(<=)
_VXX_COMPARE(>=)
#if __cplusplus >= 202002L
template <class _R1, class _P1, class _R2, class _P2>
    requires requires(const common_type_t<_R1, _R2> &__r) { __r <=> __r; }
constexpr auto operator<=>(const duration<_R1, _P1> &__x,
                           const duration<_R2, _P2> &__y)
{
    using _Cd = common_type_t<duration<_R1, _P1>, duration<_R2, _P2>>;
    return _Cd(__x).count() <=> _Cd(__y).count();
}
template <class _Clock, class _D1, class _D2>
constexpr auto operator<=>(const time_point<_Clock, _D1> &__x,
                           const time_point<_Clock, _D2> &__y)
    -> decltype(__x.time_since_epoch() <=> __y.time_since_epoch())
{
    return __x.time_since_epoch() <=> __y.time_since_epoch();
}
#else
_VXX_COMPARE(!=)
#endif
#undef _VXX_COMPARE
template <
    class _R1, class _Period, class _R2,
    enable_if_t<!__is_duration<_R2> &&
                    __is_convertible(const _R2 &, common_type_t<_R1, _R2>),
                int> = 0>
constexpr duration<common_type_t<_R1, _R2>, _Period>
operator*(const duration<_R1, _Period> &__d, const _R2 &__s)
{
    using _Cd = duration<common_type_t<_R1, _R2>, _Period>;
    return _Cd(_Cd(__d).count() * __s);
}
template <
    class _R1, class _R2, class _Period,
    enable_if_t<!__is_duration<_R1> &&
                    __is_convertible(const _R1 &, common_type_t<_R1, _R2>),
                int> = 0>
constexpr duration<common_type_t<_R1, _R2>, _Period>
operator*(const _R1 &__s, const duration<_R2, _Period> &__d)
{
    return __d * __s;
}
template <
    class _R1, class _Period, class _R2,
    enable_if_t<!__is_duration<_R2> &&
                    __is_convertible(const _R2 &, common_type_t<_R1, _R2>),
                int> = 0>
constexpr duration<common_type_t<_R1, _R2>, _Period>
operator/(const duration<_R1, _Period> &__d, const _R2 &__s)
{
    using _Cd = duration<common_type_t<_R1, _R2>, _Period>;
    return _Cd(_Cd(__d).count() / __s);
}
template <class _R1, class _P1, class _R2, class _P2>
constexpr common_type_t<_R1, _R2> operator/(const duration<_R1, _P1> &__x,
                                            const duration<_R2, _P2> &__y)
{
    using _Cd = common_type_t<duration<_R1, _P1>, duration<_R2, _P2>>;
    return _Cd(__x).count() / _Cd(__y).count();
}
template <
    class _R1, class _Period, class _R2,
    enable_if_t<!__is_duration<_R2> &&
                    __is_convertible(const _R2 &, common_type_t<_R1, _R2>),
                int> = 0>
constexpr duration<common_type_t<_R1, _R2>, _Period>
operator%(const duration<_R1, _Period> &__d, const _R2 &__s)
{
    using _Cd = duration<common_type_t<_R1, _R2>, _Period>;
    return _Cd(_Cd(__d).count() % __s);
}

using nanoseconds = duration<long, nano>;
using microseconds = duration<long, micro>;
using milliseconds = duration<long, milli>;
using seconds = duration<long>;
using minutes = duration<long, ratio<60>>;
using hours = duration<long, ratio<3600>>;
#if __cplusplus >= 202002L
using days = duration<int, ratio<86400>>;
using weeks = duration<int, ratio<604800>>;
using years = duration<int, ratio<31556952>>;
using months = duration<int, ratio<2629746>>;
#endif

// [time.point]
template <class _Clock, class _Dur> class time_point
{
    static_assert(__is_duration<_Dur>, "a point is a duration from the epoch");
    _Dur __d;

  public:
    using clock = _Clock;
    using duration = _Dur;
    using rep = typename _Dur::rep;
    using period = typename _Dur::period;
    constexpr time_point() : __d(_Dur::zero())
    {
    }
    constexpr explicit time_point(const _Dur &__x) : __d(__x)
    {
    }
    template <class _D2, enable_if_t<__is_convertible(_D2, _Dur), int> = 0>
    constexpr time_point(const time_point<_Clock, _D2> &__t)
        : __d(__t.time_since_epoch())
    {
    }
    constexpr _Dur time_since_epoch() const
    {
        return __d;
    }
    constexpr time_point &operator++()
    {
        ++__d;
        return *this;
    }
    constexpr time_point operator++(int)
    {
        return time_point(__d++);
    }
    constexpr time_point &operator--()
    {
        --__d;
        return *this;
    }
    constexpr time_point operator--(int)
    {
        return time_point(__d--);
    }
    constexpr time_point &operator+=(const _Dur &__x)
    {
        __d += __x;
        return *this;
    }
    constexpr time_point &operator-=(const _Dur &__x)
    {
        __d -= __x;
        return *this;
    }
    static constexpr time_point min() noexcept
    {
        return time_point(_Dur::min());
    }
    static constexpr time_point max() noexcept
    {
        return time_point(_Dur::max());
    }
};
template <class _Clock, class _D1, class _Rep, class _Period>
constexpr time_point<_Clock, common_type_t<_D1, duration<_Rep, _Period>>>
operator+(const time_point<_Clock, _D1> &__t,
          const duration<_Rep, _Period> &__d)
{
    using _Cd = common_type_t<_D1, duration<_Rep, _Period>>;
    return time_point<_Clock, _Cd>(__t.time_since_epoch() + __d);
}
template <class _Rep, class _Period, class _Clock, class _D2>
constexpr time_point<_Clock, common_type_t<duration<_Rep, _Period>, _D2>>
operator+(const duration<_Rep, _Period> &__d,
          const time_point<_Clock, _D2> &__t)
{
    return __t + __d;
}
template <class _Clock, class _D1, class _Rep, class _Period>
constexpr time_point<_Clock, common_type_t<_D1, duration<_Rep, _Period>>>
operator-(const time_point<_Clock, _D1> &__t,
          const duration<_Rep, _Period> &__d)
{
    using _Cd = common_type_t<_D1, duration<_Rep, _Period>>;
    return time_point<_Clock, _Cd>(__t.time_since_epoch() - __d);
}
template <class _Clock, class _D1, class _D2>
constexpr common_type_t<_D1, _D2> operator-(const time_point<_Clock, _D1> &__x,
                                            const time_point<_Clock, _D2> &__y)
{
    return __x.time_since_epoch() - __y.time_since_epoch();
}
template <class _To, class _Clock, class _Dur>
constexpr enable_if_t<__is_duration<_To>, time_point<_Clock, _To>>
time_point_cast(const time_point<_Clock, _Dur> &__t)
{
    return time_point<_Clock, _To>(
        chrono::duration_cast<_To>(__t.time_since_epoch()));
}

// [time.duration.cast]/3-9, [time.point.cast], [time.duration.alg]
template <class _To, class _Rep, class _Period>
constexpr enable_if_t<__is_duration<_To>, _To>
floor(const duration<_Rep, _Period> &__d)
{
    const _To __t = chrono::duration_cast<_To>(__d);
    return __t > __d ? _To(__t.count() - 1) : __t;
}
template <class _To, class _Rep, class _Period>
constexpr enable_if_t<__is_duration<_To>, _To>
ceil(const duration<_Rep, _Period> &__d)
{
    const _To __t = chrono::duration_cast<_To>(__d);
    return __t < __d ? _To(__t.count() + 1) : __t;
}
template <class _To, class _Rep, class _Period>
constexpr enable_if_t<__is_duration<_To>, _To>
round(const duration<_Rep, _Period> &__d)
{
    const _To __low = chrono::floor<_To>(__d), __high = _To(__low.count() + 1);
    const auto __a = __d - __low, __b = __high - __d;
    if (__a == __b)
        return __low.count() & 1 ? __high : __low;
    return __a < __b ? __low : __high;
}
#define _VXX_POINT(__name)                                                     \
    template <class _To, class _Clock, class _Dur>                             \
    constexpr enable_if_t<__is_duration<_To>, time_point<_Clock, _To>> __name( \
        const time_point<_Clock, _Dur> &__t)                                   \
    {                                                                          \
        return time_point<_Clock, _To>(                                        \
            chrono::__name<_To>(__t.time_since_epoch()));                      \
    }
_VXX_POINT(floor)
_VXX_POINT(ceil)
_VXX_POINT(round)
#undef _VXX_POINT
template <class _Rep, class _Period,
          enable_if_t<numeric_limits<_Rep>::is_signed, int> = 0>
constexpr duration<_Rep, _Period> abs(const duration<_Rep, _Period> &__d)
{
    return __d >= __d.zero() ? +__d : -__d;
}

// [time.clock.system], [time.clock.steady]
struct system_clock {
    using duration = nanoseconds;
    using rep = long;
    using period = nano;
    using time_point = chrono::time_point<system_clock>;
    static constexpr bool is_steady = false;
    static time_point now() noexcept;
    static long to_time_t(const time_point &__t) noexcept
    {
        return chrono::floor<seconds>(__t).time_since_epoch().count();
    }
    static time_point from_time_t(long __t) noexcept
    {
        return time_point(seconds(__t));
    }
};
struct steady_clock {
    using duration = nanoseconds;
    using rep = long;
    using period = nano;
    using time_point = chrono::time_point<steady_clock>;
    static constexpr bool is_steady = true;
    static time_point now() noexcept;
};
using high_resolution_clock = steady_clock;
// [time.clock.file]: the clock of <filesystem>'s times, which begins where the system's does.  (64 bits of
// nanoseconds end in 2262, and a file's time need not)
struct __file_clock {
    using rep = __int128;
    using duration = chrono::duration<rep, nano>;
    using period = nano;
    using time_point = chrono::time_point<__file_clock>;
    static constexpr bool is_steady = false;
    static time_point now() noexcept
    {
        return time_point(system_clock::now().time_since_epoch());
    }
#if __cplusplus >= 202002L
    template <class _Dur>
    static constexpr chrono::time_point<system_clock, _Dur>
    to_sys(const chrono::time_point<__file_clock, _Dur> &__t) noexcept
    {
        return chrono::time_point<system_clock, _Dur>(__t.time_since_epoch());
    }
    template <class _Dur>
    static constexpr chrono::time_point<__file_clock, _Dur>
    from_sys(const chrono::time_point<system_clock, _Dur> &__t) noexcept
    {
        return chrono::time_point<__file_clock, _Dur>(__t.time_since_epoch());
    }
#endif
};
#if __cplusplus >= 202002L
template <class _Dur> using sys_time = time_point<system_clock, _Dur>;
using sys_seconds = sys_time<seconds>;
using sys_days = sys_time<days>;
using file_clock = __file_clock;
template <class _Dur> using file_time = time_point<file_clock, _Dur>;
struct local_t {};
template <class _Dur> using local_time = time_point<local_t, _Dur>;
using local_seconds = local_time<seconds>;
using local_days = local_time<days>;
#endif

// how long from now until t, in nanoseconds: 0 when it has passed
template <class _Clock, class _Dur>
long __left_until(const time_point<_Clock, _Dur> &__t)
{
    const auto __d = __t - _Clock::now();
    if (__d <= __d.zero())
        return 0;
    // (what does not fit is for ever)
    if (__d > hours(24 * 365 * 100))
        return static_cast<long>(3600) * 24 * 365 * 100 * 1000000000;
    return chrono::ceil<nanoseconds>(__d).count();
}
} // namespace chrono

inline namespace literals
{
inline namespace chrono_literals
{
#define _VXX_LITERAL(__suffix, _Whole, _Period)                                \
    constexpr chrono::_Whole operator""__suffix(unsigned long long __n)        \
    {                                                                          \
        return chrono::_Whole(static_cast<long>(__n));                         \
    }                                                                          \
    constexpr chrono::duration<long double, _Period> operator""__suffix(       \
        long double __x)                                                       \
    {                                                                          \
        return chrono::duration<long double, _Period>(__x);                    \
    }
_VXX_LITERAL(h, hours, ratio<3600>)
_VXX_LITERAL(min, minutes, ratio<60>)
_VXX_LITERAL(s, seconds, ratio<1>)
_VXX_LITERAL(ms, milliseconds, milli)
_VXX_LITERAL(us, microseconds, micro)
_VXX_LITERAL(ns, nanoseconds, nano)
#undef _VXX_LITERAL
} // namespace chrono_literals
} // namespace literals
namespace chrono
{
using namespace literals::chrono_literals;
}

} // namespace __v1
} // namespace std

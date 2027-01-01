// C++20's calendars [time.cal], times of day [time.hms] and local times, for <chrono>.
#pragma once
#include <__v/chrono.h>
#include <compare>

namespace std
{
inline namespace __v1
{
namespace chrono
{

struct local_t {};
template <class _Dur> using local_time = time_point<local_t, _Dur>;
using local_seconds = local_time<seconds>;
using local_days = local_time<days>;

struct last_spec {
    explicit last_spec() = default;
};
inline constexpr last_spec last{};

#define _VXX_STEPS(_Self, _By)                                                 \
    constexpr _Self &operator++() noexcept                                     \
    {                                                                          \
        return *this += _By(1);                                                \
    }                                                                          \
    constexpr _Self operator++(int) noexcept                                   \
    {                                                                          \
        const _Self __x = *this;                                               \
        ++*this;                                                               \
        return __x;                                                            \
    }                                                                          \
    constexpr _Self &operator--() noexcept                                     \
    {                                                                          \
        return *this -= _By(1);                                                \
    }                                                                          \
    constexpr _Self operator--(int) noexcept                                   \
    {                                                                          \
        const _Self __x = *this;                                               \
        --*this;                                                               \
        return __x;                                                            \
    }                                                                          \
    constexpr _Self &operator+=(const _By &__d) noexcept                       \
    {                                                                          \
        return *this = *this + __d;                                            \
    }                                                                          \
    constexpr _Self &operator-=(const _By &__d) noexcept                       \
    {                                                                          \
        return *this = *this - __d;                                            \
    }                                                                          \
    friend constexpr _Self operator+(const _By &__d,                           \
                                     const _Self &__x) noexcept                \
    {                                                                          \
        return __x + __d;                                                      \
    }                                                                          \
    friend constexpr _Self operator-(const _Self &__x,                         \
                                     const _By &__d) noexcept                  \
    {                                                                          \
        return __x + -__d;                                                     \
    }

// [time.cal.day]
class day
{
    unsigned char __d;

  public:
    day() = default;
    constexpr explicit day(unsigned __x) noexcept
        : __d(static_cast<unsigned char>(__x))
    {
    }
    constexpr explicit operator unsigned() const noexcept
    {
        return __d;
    }
    constexpr bool ok() const noexcept
    {
        return __d >= 1 && __d <= 31;
    }
    friend constexpr bool operator==(const day &,
                                     const day &) noexcept = default;
    friend constexpr strong_ordering
    operator<=>(const day &, const day &) noexcept = default;
    friend constexpr day operator+(const day &__x, const days &__y) noexcept
    {
        return day(__x.__d + static_cast<unsigned>(__y.count()));
    }
    friend constexpr days operator-(const day &__x, const day &__y) noexcept
    {
        return days(__x.__d - __y.__d);
    }
    _VXX_STEPS(day, days)
};

// [time.cal.month]
class month
{
    unsigned char __m;

  public:
    month() = default;
    constexpr explicit month(unsigned __x) noexcept
        : __m(static_cast<unsigned char>(__x))
    {
    }
    constexpr explicit operator unsigned() const noexcept
    {
        return __m;
    }
    constexpr bool ok() const noexcept
    {
        return __m >= 1 && __m <= 12;
    }
    friend constexpr bool operator==(const month &,
                                     const month &) noexcept = default;
    friend constexpr strong_ordering
    operator<=>(const month &, const month &) noexcept = default;
    friend constexpr month operator+(const month &__x,
                                     const months &__y) noexcept
    {
        const long __n = (static_cast<long>(__x.__m) + __y.count() - 1) % 12;
        return month(static_cast<unsigned>(__n < 0 ? __n + 13 : __n + 1));
    }
    friend constexpr months operator-(const month &__x,
                                      const month &__y) noexcept
    {
        const int __n = (__x.__m - __y.__m) % 12;
        return months(__n < 0 ? __n + 12 : __n);
    }
    _VXX_STEPS(month, months)
};

// [time.cal.year]
class year
{
    short __y;

  public:
    year() = default;
    constexpr explicit year(int __x) noexcept : __y(static_cast<short>(__x))
    {
    }
    constexpr year operator+() const noexcept
    {
        return *this;
    }
    constexpr year operator-() const noexcept
    {
        return year(-__y);
    }
    constexpr bool is_leap() const noexcept
    {
        return __y % 4 == 0 && (__y % 100 != 0 || __y % 400 == 0);
    }
    constexpr explicit operator int() const noexcept
    {
        return __y;
    }
    constexpr bool ok() const noexcept
    {
        return __y != -32768;
    }
    static constexpr year min() noexcept
    {
        return year(-32767);
    }
    static constexpr year max() noexcept
    {
        return year(32767);
    }
    friend constexpr bool operator==(const year &,
                                     const year &) noexcept = default;
    friend constexpr strong_ordering
    operator<=>(const year &, const year &) noexcept = default;
    friend constexpr year operator+(const year &__x, const years &__d) noexcept
    {
        return year(__x.__y + __d.count());
    }
    friend constexpr years operator-(const year &__x, const year &__z) noexcept
    {
        return years(__x.__y - __z.__y);
    }
    _VXX_STEPS(year, years)
};

// the days from 1970-01-01 to a date, and back (a year that begins in March has its leap day at its end)
constexpr int __days_of(int __y, unsigned __m, unsigned __d) noexcept
{
    __y -= __m <= 2;
    const int __era = (__y >= 0 ? __y : __y - 399) / 400;
    const auto __of_era = static_cast<unsigned>(__y - __era * 400);
    const unsigned __of_year =
        (153 * (__m > 2 ? __m - 3 : __m + 9) + 2) / 5 + __d - 1;
    return __era * 146097 +
           static_cast<int>(__of_era * 365 + __of_era / 4 - __of_era / 100 +
                            __of_year) -
           719468;
}

// [time.cal.wd]
class weekday_indexed;
class weekday_last;
class weekday
{
    unsigned char __w;
    static constexpr unsigned __from(int __n) noexcept
    {
        const int __r = (__n % 7 + 11) % 7; // (1970-01-01 was a Thursday)
        return static_cast<unsigned>(__r);
    }

  public:
    weekday() = default;
    constexpr explicit weekday(unsigned __x) noexcept
        : __w(static_cast<unsigned char>(__x == 7 ? 0 : __x))
    {
    }
    constexpr weekday(const sys_days &__t) noexcept
        : weekday(__from(__t.time_since_epoch().count()))
    {
    }
    constexpr explicit weekday(const local_days &__t) noexcept
        : weekday(__from(__t.time_since_epoch().count()))
    {
    }
    constexpr unsigned c_encoding() const noexcept
    {
        return __w;
    }
    constexpr unsigned iso_encoding() const noexcept
    {
        return __w ? __w : 7;
    }
    constexpr bool ok() const noexcept
    {
        return __w <= 6;
    }
    constexpr weekday_indexed operator[](unsigned) const noexcept;
    constexpr weekday_last operator[](last_spec) const noexcept;
    friend constexpr bool operator==(const weekday &,
                                     const weekday &) noexcept = default;
    friend constexpr weekday operator+(const weekday &__x,
                                       const days &__d) noexcept
    {
        const long __n = (static_cast<long>(__x.__w) + __d.count()) % 7;
        return weekday(static_cast<unsigned>(__n < 0 ? __n + 7 : __n));
    }
    friend constexpr days operator-(const weekday &__x,
                                    const weekday &__y) noexcept
    {
        const int __n = (__x.__w - __y.__w) % 7;
        return days(__n < 0 ? __n + 7 : __n);
    }
    _VXX_STEPS(weekday, days)
};
#undef _VXX_STEPS

// [time.cal.wdidx]
class weekday_indexed
{
    chrono::weekday __w;
    unsigned char __i;

  public:
    weekday_indexed() = default;
    constexpr weekday_indexed(const chrono::weekday &__x, unsigned __n) noexcept
        : __w(__x), __i(static_cast<unsigned char>(__n))
    {
    }
    constexpr chrono::weekday weekday() const noexcept
    {
        return __w;
    }
    constexpr unsigned index() const noexcept
    {
        return __i;
    }
    constexpr bool ok() const noexcept
    {
        return __w.ok() && __i >= 1 && __i <= 5;
    }
    friend constexpr bool
    operator==(const weekday_indexed &,
               const weekday_indexed &) noexcept = default;
};
// [time.cal.wdlast]
class weekday_last
{
    chrono::weekday __w;

  public:
    constexpr explicit weekday_last(const chrono::weekday &__x) noexcept
        : __w(__x)
    {
    }
    constexpr chrono::weekday weekday() const noexcept
    {
        return __w;
    }
    constexpr bool ok() const noexcept
    {
        return __w.ok();
    }
    friend constexpr bool operator==(const weekday_last &,
                                     const weekday_last &) noexcept = default;
};
constexpr weekday_indexed weekday::operator[](unsigned __i) const noexcept
{
    return {*this, __i};
}
constexpr weekday_last weekday::operator[](last_spec) const noexcept
{
    return weekday_last(*this);
}

inline constexpr month January(1), February(2), March(3), April(4), May(5),
    June(6), July(7), August(8), September(9), October(10), November(11),
    December(12);
inline constexpr weekday Sunday(0), Monday(1), Tuesday(2), Wednesday(3),
    Thursday(4), Friday(5), Saturday(6);

constexpr unsigned __last_day(int __y, unsigned __m) noexcept
{
    return __m == 2 ? 28 + chrono::year(__y).is_leap()
                    : 30 + ((__m + (__m >> 3)) & 1);
}

// What the classes of a date have: the parts of it, and how two compare.  _VXX_PART is a part, with the function of its name
#define _VXX_PART(_Tp, __name, __m)                                            \
    constexpr chrono::_Tp __name() const noexcept                              \
    {                                                                          \
        return __m;                                                            \
    }
#define _VXX_EQUAL(_Self)                                                      \
    friend constexpr bool operator==(const _Self &, const _Self &) noexcept =  \
        default;
#define _VXX_ORDER(_Self)                                                      \
    _VXX_EQUAL(_Self)                                                          \
    friend constexpr strong_ordering operator<=>(                              \
        const _Self &, const _Self &) noexcept = default;

// [time.cal.md]
class month_day
{
    chrono::month __m;
    chrono::day __d;

  public:
    month_day() = default;
    constexpr month_day(const chrono::month &__x,
                        const chrono::day &__y) noexcept
        : __m(__x), __d(__y)
    {
    }
    _VXX_PART(month, month, __m)
    _VXX_PART(day, day, __d)
    constexpr bool ok() const noexcept
    {
        return __m.ok() && __d.ok() &&
               static_cast<unsigned>(__d) <=
                   chrono::__last_day(2000, static_cast<unsigned>(__m));
    }
    _VXX_ORDER(month_day)
};
// [time.cal.mdlast]
class month_day_last
{
    chrono::month __m;

  public:
    constexpr explicit month_day_last(const chrono::month &__x) noexcept
        : __m(__x)
    {
    }
    _VXX_PART(month, month, __m)
    constexpr bool ok() const noexcept
    {
        return __m.ok();
    }
    _VXX_ORDER(month_day_last)
};
// [time.cal.mwd]
class month_weekday
{
    chrono::month __m;
    chrono::weekday_indexed __w;

  public:
    constexpr month_weekday(const chrono::month &__x,
                            const chrono::weekday_indexed &__y) noexcept
        : __m(__x), __w(__y)
    {
    }
    _VXX_PART(month, month, __m)
    _VXX_PART(weekday_indexed, weekday_indexed, __w)
    constexpr bool ok() const noexcept
    {
        return __m.ok() && __w.ok();
    }
    _VXX_EQUAL(month_weekday)
};
// [time.cal.mwdlast]
class month_weekday_last
{
    chrono::month __m;
    chrono::weekday_last __w;

  public:
    constexpr month_weekday_last(const chrono::month &__x,
                                 const chrono::weekday_last &__y) noexcept
        : __m(__x), __w(__y)
    {
    }
    _VXX_PART(month, month, __m)
    _VXX_PART(weekday_last, weekday_last, __w)
    constexpr bool ok() const noexcept
    {
        return __m.ok() && __w.ok();
    }
    _VXX_EQUAL(month_weekday_last)
};

// Months and years are added to a date in its first part.  What converts to both is years, so that months' are templates
// ([time.cal.ym.nonmembers]/5)
#define _VXX_DATE_STEPS(_Self, ...)                                            \
    template <int = 0> constexpr _Self &operator+=(const months &__n) noexcept \
    {                                                                          \
        return *this = *this + __n;                                            \
    }                                                                          \
    template <int = 0> constexpr _Self &operator-=(const months &__n) noexcept \
    {                                                                          \
        return *this = *this - __n;                                            \
    }                                                                          \
    constexpr _Self &operator+=(const years &__n) noexcept                     \
    {                                                                          \
        return *this = *this + __n;                                            \
    }                                                                          \
    constexpr _Self &operator-=(const years &__n) noexcept                     \
    {                                                                          \
        return *this = *this - __n;                                            \
    }                                                                          \
    template <int = 0>                                                         \
    friend constexpr _Self operator+(const _Self &__x,                         \
                                     const months &__n) noexcept               \
    {                                                                          \
        const year_month __s =                                                 \
            year_month(__x.year(), __x.month()).__plus(__n);                   \
        return _Self(__VA_ARGS__);                                             \
    }                                                                          \
    template <int = 0>                                                         \
    friend constexpr _Self operator+(const months &__n,                        \
                                     const _Self &__x) noexcept                \
    {                                                                          \
        return __x + __n;                                                      \
    }                                                                          \
    template <int = 0>                                                         \
    friend constexpr _Self operator-(const _Self &__x,                         \
                                     const months &__n) noexcept               \
    {                                                                          \
        return __x + -__n;                                                     \
    }                                                                          \
    friend constexpr _Self operator+(const _Self &__x,                         \
                                     const years &__n) noexcept                \
    {                                                                          \
        const year_month __s(__x.year() + __n, __x.month());                   \
        return _Self(__VA_ARGS__);                                             \
    }                                                                          \
    friend constexpr _Self operator+(const years &__n,                         \
                                     const _Self &__x) noexcept                \
    {                                                                          \
        return __x + __n;                                                      \
    }                                                                          \
    friend constexpr _Self operator-(const _Self &__x,                         \
                                     const years &__n) noexcept                \
    {                                                                          \
        return __x + -__n;                                                     \
    }

// [time.cal.ym]
class year_month
{
    chrono::year __y;
    chrono::month __m;

  public:
    year_month() = default;
    constexpr year_month(const chrono::year &__x,
                         const chrono::month &__z) noexcept
        : __y(__x), __m(__z)
    {
    }
    _VXX_PART(year, year, __y)
    _VXX_PART(month, month, __m)
    constexpr bool ok() const noexcept
    {
        return __y.ok() && __m.ok();
    }
    constexpr year_month __plus(const months &__d) const noexcept
    {
        const int __n =
            static_cast<int>(static_cast<unsigned>(__m)) - 1 + __d.count();
        const int __by = (__n >= 0 ? __n : __n - 11) / 12;
        return {__y + years(__by),
                chrono::month(static_cast<unsigned>(__n - __by * 12 + 1))};
    }
    _VXX_ORDER(year_month)
    _VXX_DATE_STEPS(year_month, __s)
    friend constexpr months operator-(const year_month &__a,
                                      const year_month &__b) noexcept
    {
        return months((static_cast<int>(__a.__y) - static_cast<int>(__b.__y)) *
                          12 +
                      static_cast<int>(static_cast<unsigned>(__a.__m)) -
                      static_cast<int>(static_cast<unsigned>(__b.__m)));
    }
};
class year_month_day_last;
// [time.cal.ymd]
class year_month_day
{
    chrono::year __y;
    chrono::month __m;
    chrono::day __d;

    static constexpr year_month_day __from(int __n) noexcept
    {
        __n += 719468;
        const int __era = (__n >= 0 ? __n : __n - 146096) / 146097;
        const auto __of_era = static_cast<unsigned>(__n - __era * 146097);
        const unsigned __yoe = (__of_era - __of_era / 1460 + __of_era / 36524 -
                                __of_era / 146096) /
                               365;
        const unsigned __of_year =
            __of_era - (365 * __yoe + __yoe / 4 - __yoe / 100);
        const unsigned __x = (5 * __of_year + 2) / 153;
        const unsigned __month = __x < 10 ? __x + 3 : __x - 9;
        return {chrono::year(static_cast<int>(__yoe) + __era * 400 +
                             (__month <= 2)),
                chrono::month(__month),
                chrono::day(__of_year - (153 * __x + 2) / 5 + 1)};
    }

  public:
    year_month_day() = default;
    constexpr year_month_day(const chrono::year &__x, const chrono::month &__z,
                             const chrono::day &__w) noexcept
        : __y(__x), __m(__z), __d(__w)
    {
    }
    constexpr year_month_day(const year_month_day_last &) noexcept;
    constexpr year_month_day(const sys_days &__t) noexcept
        : year_month_day(__from(__t.time_since_epoch().count()))
    {
    }
    constexpr explicit year_month_day(const local_days &__t) noexcept
        : year_month_day(__from(__t.time_since_epoch().count()))
    {
    }
    _VXX_DATE_STEPS(year_month_day, __s.year(), __s.month(), __x.day())
    _VXX_PART(year, year, __y)
    _VXX_PART(month, month, __m)
    _VXX_PART(day, day, __d)
    constexpr operator sys_days() const noexcept
    {
        return sys_days(days(chrono::__days_of(static_cast<int>(__y),
                                               static_cast<unsigned>(__m),
                                               static_cast<unsigned>(__d))));
    }
    constexpr explicit operator local_days() const noexcept
    {
        return local_days(sys_days(*this).time_since_epoch());
    }
    constexpr bool ok() const noexcept
    {
        return __y.ok() && __m.ok() && __d.ok() &&
               static_cast<unsigned>(__d) <=
                   chrono::__last_day(static_cast<int>(__y),
                                      static_cast<unsigned>(__m));
    }
    _VXX_ORDER(year_month_day)
};
// [time.cal.ymdlast]
class year_month_day_last
{
    chrono::year __y;
    chrono::month_day_last __l;

  public:
    constexpr year_month_day_last(const chrono::year &__x,
                                  const chrono::month_day_last &__z) noexcept
        : __y(__x), __l(__z)
    {
    }
    _VXX_DATE_STEPS(year_month_day_last, __s.year(),
                    chrono::month_day_last(__s.month()))
    _VXX_PART(year, year, __y)
    _VXX_PART(month, month, __l.month())
    _VXX_PART(month_day_last, month_day_last, __l)
    constexpr chrono::day day() const noexcept
    {
        return chrono::day(chrono::__last_day(
            static_cast<int>(__y), static_cast<unsigned>(__l.month())));
    }
    constexpr operator sys_days() const noexcept
    {
        return year_month_day(__y, month(), day());
    }
    constexpr explicit operator local_days() const noexcept
    {
        return local_days(sys_days(*this).time_since_epoch());
    }
    constexpr bool ok() const noexcept
    {
        return __y.ok() && __l.ok();
    }
    _VXX_ORDER(year_month_day_last)
};
constexpr year_month_day::year_month_day(
    const year_month_day_last &__x) noexcept
    : year_month_day(__x.year(), __x.month(), __x.day())
{
}

// [time.cal.ymwd]
class year_month_weekday
{
    chrono::year __y;
    chrono::month __m;
    chrono::weekday_indexed __w;

  public:
    year_month_weekday() = default;
    constexpr year_month_weekday(const chrono::year &__x,
                                 const chrono::month &__z,
                                 const chrono::weekday_indexed &__i) noexcept
        : __y(__x), __m(__z), __w(__i)
    {
    }
    constexpr year_month_weekday(const sys_days &__t) noexcept
        : year_month_weekday(year_month_day(__t), chrono::weekday(__t))
    {
    }
    constexpr explicit year_month_weekday(const local_days &__t) noexcept
        : year_month_weekday(year_month_day(__t), chrono::weekday(__t))
    {
    }
    constexpr year_month_weekday(const year_month_day &__d,
                                 const chrono::weekday &__x) noexcept
        : __y(__d.year()), __m(__d.month()),
          __w(__x, (static_cast<unsigned>(__d.day()) + 6) / 7)
    {
    }
    _VXX_DATE_STEPS(year_month_weekday, __s.year(), __s.month(),
                    __x.weekday_indexed())
    _VXX_PART(year, year, __y)
    _VXX_PART(month, month, __m)
    _VXX_PART(weekday, weekday, __w.weekday())
    _VXX_PART(weekday_indexed, weekday_indexed, __w)
    constexpr unsigned index() const noexcept
    {
        return __w.index();
    }
    constexpr operator sys_days() const noexcept
    {
        const sys_days __first = year_month_day(__y, __m, chrono::day(1));
        return __first + (__w.weekday() - chrono::weekday(__first)) +
               days((static_cast<int>(__w.index()) - 1) * 7);
    }
    constexpr explicit operator local_days() const noexcept
    {
        return local_days(sys_days(*this).time_since_epoch());
    }
    constexpr bool ok() const noexcept
    {
        return __y.ok() && __m.ok() && __w.ok() &&
               (__w.index() < 5 ||
                year_month_day(sys_days(*this)).month() == __m);
    }
    _VXX_EQUAL(year_month_weekday)
};
// [time.cal.ymwdlast]
class year_month_weekday_last
{
    chrono::year __y;
    chrono::month __m;
    chrono::weekday_last __w;

  public:
    constexpr year_month_weekday_last(const chrono::year &__x,
                                      const chrono::month &__z,
                                      const chrono::weekday_last &__l) noexcept
        : __y(__x), __m(__z), __w(__l)
    {
    }
    _VXX_DATE_STEPS(year_month_weekday_last, __s.year(), __s.month(),
                    __x.weekday_last())
    _VXX_PART(year, year, __y)
    _VXX_PART(month, month, __m)
    _VXX_PART(weekday, weekday, __w.weekday())
    _VXX_PART(weekday_last, weekday_last, __w)
    constexpr operator sys_days() const noexcept
    {
        const sys_days __end = year_month_day_last(__y, month_day_last(__m));
        return __end - (chrono::weekday(__end) - __w.weekday());
    }
    constexpr explicit operator local_days() const noexcept
    {
        return local_days(sys_days(*this).time_since_epoch());
    }
    constexpr bool ok() const noexcept
    {
        return __y.ok() && __m.ok() && __w.ok();
    }
    _VXX_EQUAL(year_month_weekday_last)
};
#undef _VXX_PART
#undef _VXX_EQUAL
#undef _VXX_ORDER

#undef _VXX_DATE_STEPS

// [time.cal.operators]
#define _VXX_SLASH(_Result, _Left, _Right, ...)                                \
    constexpr _Result operator/(_Left __x, _Right __y) noexcept                \
    {                                                                          \
        return _Result(__VA_ARGS__);                                           \
    }
_VXX_SLASH(year_month, const year &, const month &, __x, __y)
_VXX_SLASH(year_month, const year &, int, __x,
           month(static_cast<unsigned>(__y)))
#define _VXX_WITH_MONTH(_Result, _Other)                                       \
    _VXX_SLASH(_Result, const month &, _Other, __x, __y)                       \
    _VXX_SLASH(_Result, int, _Other, month(static_cast<unsigned>(__x)), __y)   \
    _VXX_SLASH(_Result, _Other, const month &, __y, __x)                       \
    _VXX_SLASH(_Result, _Other, int, month(static_cast<unsigned>(__y)), __x)
_VXX_WITH_MONTH(month_day, const day &)
_VXX_WITH_MONTH(month_weekday, const weekday_indexed &)
_VXX_WITH_MONTH(month_weekday_last, const weekday_last &)
#undef _VXX_WITH_MONTH
_VXX_SLASH(month_day, const month &, int, __x, day(static_cast<unsigned>(__y)))
_VXX_SLASH(month_day_last, const month &, last_spec, __x)
_VXX_SLASH(month_day_last, int, last_spec, month(static_cast<unsigned>(__x)))
_VXX_SLASH(month_day_last, last_spec, const month &, __y)
_VXX_SLASH(month_day_last, last_spec, int, month(static_cast<unsigned>(__y)))
_VXX_SLASH(year_month_day, const year_month &, const day &, __x.year(),
           __x.month(), __y)
_VXX_SLASH(year_month_day, const year_month &, int, __x.year(), __x.month(),
           day(static_cast<unsigned>(__y)))
_VXX_SLASH(year_month_day_last, const year_month &, last_spec, __x.year(),
           month_day_last(__x.month()))
_VXX_SLASH(year_month_weekday, const year_month &, const weekday_indexed &,
           __x.year(), __x.month(), __y)
_VXX_SLASH(year_month_weekday_last, const year_month &, const weekday_last &,
           __x.year(), __x.month(), __y)
#define _VXX_WITH_YEAR(_Result, _Other, ...)                                   \
    constexpr _Result __slash(const year &__y, _Other __x) noexcept            \
    {                                                                          \
        return _Result(__y, __VA_ARGS__);                                      \
    }                                                                          \
    _VXX_SLASH(_Result, const year &, _Other, chrono::__slash(__x, __y))       \
    _VXX_SLASH(_Result, int, _Other, chrono::__slash(year(__x), __y))          \
    _VXX_SLASH(_Result, _Other, const year &, chrono::__slash(__y, __x))       \
    _VXX_SLASH(_Result, _Other, int, chrono::__slash(year(__y), __x))
_VXX_WITH_YEAR(year_month_day, const month_day &, __x.month(), __x.day())
_VXX_WITH_YEAR(year_month_day_last, const month_day_last &, __x)
_VXX_WITH_YEAR(year_month_weekday, const month_weekday &, __x.month(),
               __x.weekday_indexed())
_VXX_WITH_YEAR(year_month_weekday_last, const month_weekday_last &, __x.month(),
               __x.weekday_last())
#undef _VXX_WITH_YEAR
#undef _VXX_SLASH

// [time.hms]
constexpr unsigned __fraction_digits(long __den) noexcept
{
    // (of 1/den: how many until nothing is left, or 6)
    long __rest = 1 % __den;
    for (unsigned __i = 0; __i <= 18; ++__i) {
        if (!__rest)
            return __i;
        __rest = static_cast<long>(static_cast<__int128>(__rest) * 10 % __den);
    }
    return 6;
}
constexpr long __power_of_ten(unsigned __n) noexcept
{
    long __x = 1;
    while (__n--)
        __x *= 10;
    return __x;
}
template <class _Dur> class hh_mm_ss
{
  public:
    static constexpr unsigned fractional_width =
        chrono::__fraction_digits(_Dur::period::den);
    using precision =
        duration<common_type_t<typename _Dur::rep, seconds::rep>,
                 ratio<1, chrono::__power_of_ten(fractional_width)>>;

  private:
    bool __n;
    chrono::hours __h;
    chrono::minutes __m;
    chrono::seconds __s;
    precision __f;

  public:
    constexpr hh_mm_ss() noexcept : hh_mm_ss(_Dur::zero())
    {
    }
    constexpr explicit hh_mm_ss(_Dur __d)
        : __n(__d < _Dur::zero()), __h(), __m(), __s(), __f()
    {
        auto __x = __n ? -__d : +__d; // ([time.hms.members]/3: abs(d))
        __h = chrono::duration_cast<chrono::hours>(__x);
        __m = chrono::duration_cast<chrono::minutes>(__x - __h);
        __s = chrono::duration_cast<chrono::seconds>(__x - __h - __m);
        if constexpr (treat_as_floating_point_v<typename precision::rep>)
            __f = __x - __h - __m - __s;
        else
            __f = chrono::duration_cast<precision>(__x - __h - __m - __s);
    }
    constexpr bool is_negative() const noexcept
    {
        return __n;
    }
    constexpr chrono::hours hours() const noexcept
    {
        return __h;
    }
    constexpr chrono::minutes minutes() const noexcept
    {
        return __m;
    }
    constexpr chrono::seconds seconds() const noexcept
    {
        return __s;
    }
    constexpr precision subseconds() const noexcept
    {
        return __f;
    }
    constexpr explicit operator precision() const noexcept
    {
        return to_duration();
    }
    constexpr precision to_duration() const noexcept
    {
        const precision __x = __h + __m + __s + __f;
        return __n ? -__x : __x;
    }
};

// [time.12]
constexpr bool is_am(const hours &__h) noexcept
{
    return __h >= hours(0) && __h < hours(12);
}
constexpr bool is_pm(const hours &__h) noexcept
{
    return __h >= hours(12) && __h < hours(24);
}
constexpr hours make12(const hours &__h) noexcept
{
    const long __n = __h.count() % 12;
    return hours(__n ? __n : 12);
}
constexpr hours make24(const hours &__h, bool __pm) noexcept
{
    return hours(__h.count() % 12 + (__pm ? 12 : 0));
}

} // namespace chrono

inline namespace literals
{
inline namespace chrono_literals
{
constexpr chrono::day operator""d(unsigned long long __d) noexcept
{
    return chrono::day(static_cast<unsigned>(__d));
}
constexpr chrono::year operator""y(unsigned long long __y) noexcept
{
    return chrono::year(static_cast<int>(__y));
}
} // namespace chrono_literals
} // namespace literals

} // namespace __v1
} // namespace std

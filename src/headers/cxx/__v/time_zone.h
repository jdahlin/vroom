// C++20's clocks with leap seconds [time.clock] and time zones [time.zone], for <chrono>.
//
// The database is the tzdata.zi and the leapseconds of the system, which libv++.a reads when a program first asks for it.
#pragma once
#include <__v/time_text.h>
#include <concepts>
#include <stdexcept>
#include <string>
#include <vector>

namespace std
{
inline namespace __v1
{
namespace chrono
{

// ---- clocks ----

// [time.traits.is.clock]
template <class _Tp> struct is_clock : false_type {};
template <class _Tp>
    requires requires {
        typename _Tp::rep;
        typename _Tp::period;
        typename _Tp::duration;
        typename _Tp::time_point;
        _Tp::is_steady;
        _Tp::now();
    }
struct is_clock<_Tp> : true_type {};
template <class _Tp> inline constexpr bool is_clock_v = is_clock<_Tp>::value;

class utc_clock;
template <class _Dur> using utc_time = time_point<utc_clock, _Dur>;
using utc_seconds = utc_time<seconds>;
class tai_clock;
template <class _Dur> using tai_time = time_point<tai_clock, _Dur>;
using tai_seconds = tai_time<seconds>;
class gps_clock;
template <class _Dur> using gps_time = time_point<gps_clock, _Dur>;
using gps_seconds = gps_time<seconds>;

// [time.clock.utc.nonmembers]
struct leap_second_info {
    bool is_leap_second;
    seconds elapsed;
};
leap_second_info __leap_info(const utc_seconds &);
seconds __leaps_before(const sys_seconds &);
template <class _Dur>
leap_second_info get_leap_second_info(const utc_time<_Dur> &__t)
{
    return chrono::__leap_info(chrono::floor<seconds>(__t));
}

// [time.clock.utc]
class utc_clock
{
  public:
    using rep = long;
    using period = nano;
    using duration = nanoseconds;
    using time_point = chrono::time_point<utc_clock>;
    static constexpr bool is_steady = false;
    static time_point now()
    {
        return from_sys(system_clock::now());
    }
    template <class _Dur>
    static sys_time<common_type_t<_Dur, seconds>>
    to_sys(const utc_time<_Dur> &__t)
    {
        using _Cd = common_type_t<_Dur, seconds>;
        const leap_second_info __i = chrono::get_leap_second_info(__t);
        const sys_time<_Cd> __s(__t.time_since_epoch() - __i.elapsed);
        // (the last moment before the leap second)
        if (__i.is_leap_second)
            return chrono::floor<seconds>(__s) + seconds(1) - _Cd(1);
        return __s;
    }
    template <class _Dur>
    static utc_time<common_type_t<_Dur, seconds>>
    from_sys(const sys_time<_Dur> &__t)
    {
        return utc_time<common_type_t<_Dur, seconds>>(
            __t.time_since_epoch() +
            chrono::__leaps_before(chrono::floor<seconds>(__t)));
    }
};
// [time.clock.tai], [time.clock.gps]: clocks a number of seconds from utc's
#define _VXX_CLOCK(__name, __seconds)                                          \
    class __name##_clock                                                       \
    {                                                                          \
      public:                                                                  \
        using rep = long;                                                      \
        using period = nano;                                                   \
        using duration = nanoseconds;                                          \
        using time_point = chrono::time_point<__name##_clock>;                 \
        static constexpr bool is_steady = false;                               \
        static time_point now()                                                \
        {                                                                      \
            return from_utc(utc_clock::now());                                 \
        }                                                                      \
        template <class _Dur>                                                  \
        static utc_time<common_type_t<_Dur, seconds>>                          \
        to_utc(const __name##_time<_Dur> &__t) noexcept                        \
        {                                                                      \
            return utc_time<common_type_t<_Dur, seconds>>(                     \
                __t.time_since_epoch() + seconds(__seconds));                  \
        }                                                                      \
        template <class _Dur>                                                  \
        static __name##_time<common_type_t<_Dur, seconds>>                     \
        from_utc(const utc_time<_Dur> &__t) noexcept                           \
        {                                                                      \
            return __name##_time<common_type_t<_Dur, seconds>>(                \
                __t.time_since_epoch() - seconds(__seconds));                  \
        }                                                                      \
    };
_VXX_CLOCK(tai, -378691210)
_VXX_CLOCK(gps, 315964809)
#undef _VXX_CLOCK

// [time.clock.cast]
template <class _To, class _From> struct clock_time_conversion {};
template <class _Clock> struct clock_time_conversion<_Clock, _Clock> {
    template <class _Dur>
    time_point<_Clock, _Dur>
    operator()(const time_point<_Clock, _Dur> &__t) const
    {
        return __t;
    }
};
template <> struct clock_time_conversion<system_clock, system_clock> {
    template <class _Dur>
    sys_time<_Dur> operator()(const sys_time<_Dur> &__t) const
    {
        return __t;
    }
};
template <> struct clock_time_conversion<utc_clock, utc_clock> {
    template <class _Dur>
    utc_time<_Dur> operator()(const utc_time<_Dur> &__t) const
    {
        return __t;
    }
};
template <> struct clock_time_conversion<utc_clock, system_clock> {
    template <class _Dur> auto operator()(const sys_time<_Dur> &__t) const
    {
        return utc_clock::from_sys(__t);
    }
};
template <> struct clock_time_conversion<system_clock, utc_clock> {
    template <class _Dur> auto operator()(const utc_time<_Dur> &__t) const
    {
        return utc_clock::to_sys(__t);
    }
};
#define _VXX_CONVERSION(_Via, __name)                                          \
    template <class _From>                                                     \
        requires requires(const time_point<_From, seconds> &__t) {             \
            _From::to_##__name(__t);                                           \
        }                                                                      \
    struct clock_time_conversion<_Via, _From> {                                \
        template <class _Dur>                                                  \
        auto operator()(const time_point<_From, _Dur> &__t) const              \
        {                                                                      \
            return _From::to_##__name(__t);                                    \
        }                                                                      \
    };                                                                         \
    template <class _To>                                                       \
        requires requires(const time_point<_Via, seconds> &__t) {              \
            _To::from_##__name(__t);                                           \
        }                                                                      \
    struct clock_time_conversion<_To, _Via> {                                  \
        template <class _Dur>                                                  \
        auto operator()(const time_point<_Via, _Dur> &__t) const               \
        {                                                                      \
            return _To::from_##__name(__t);                                    \
        }                                                                      \
    };
_VXX_CONVERSION(system_clock, sys)
_VXX_CONVERSION(utc_clock, utc)
#undef _VXX_CONVERSION
template <class _To, class _From, class _Dur>
concept __clock_converts = requires(const time_point<_From, _Dur> &__t) {
    clock_time_conversion<_To, _From>()(__t);
};
template <class _To, class _From, class _Dur>
auto clock_cast(const time_point<_From, _Dur> &__t)
{
    if constexpr (__clock_converts<_To, _From, _Dur>) {
        return clock_time_conversion<_To, _From>()(__t);
    } else {
        constexpr bool __sys = __clock_converts<system_clock, _From, _Dur>;
        constexpr bool __utc = __clock_converts<utc_clock, _From, _Dur>;
        constexpr bool __from_sys = __clock_converts<_To, system_clock, _Dur>;
        constexpr bool __from_utc = __clock_converts<_To, utc_clock, _Dur>;
        static_assert((__sys || __utc) && (__from_sys || __from_utc),
                      "these clocks have no conversion [time.clock.cast.fn]");
        if constexpr (__sys && __from_sys) {
            return clock_time_conversion<_To, system_clock>()(
                clock_time_conversion<system_clock, _From>()(__t));
        } else if constexpr (__utc && __from_utc) {
            return clock_time_conversion<_To, utc_clock>()(
                clock_time_conversion<utc_clock, _From>()(__t));
        } else if constexpr (__sys) {
            return clock_time_conversion<_To, utc_clock>()(utc_clock::from_sys(
                clock_time_conversion<system_clock, _From>()(__t)));
        } else {
            return clock_time_conversion<_To, system_clock>()(utc_clock::to_sys(
                clock_time_conversion<utc_clock, _From>()(__t)));
        }
    }
}

// ---- time zones ----

// [time.zone.info]
struct sys_info {
    sys_seconds begin;
    sys_seconds end;
    seconds offset;
    minutes save;
    string abbrev;
};
struct local_info {
    static constexpr int unique = 0;
    static constexpr int nonexistent = 1;
    static constexpr int ambiguous = 2;
    int result;
    sys_info first;
    sys_info second;
};

// [time.zone.exception]
struct __time_value; // (a time as it is written, <__v/time_text.h>)
template <class _Tp> __time_value __time_value_of(const _Tp &);
class nonexistent_local_time : public runtime_error
{
  public:
    template <class _Dur>
    nonexistent_local_time(const local_time<_Dur> &__t, const local_info &__i)
        : nonexistent_local_time(chrono::__time_value_of(__t), __i)
    {
    }
    nonexistent_local_time(const __time_value &, const local_info &);
    ~nonexistent_local_time() noexcept override;
};
class ambiguous_local_time : public runtime_error
{
  public:
    template <class _Dur>
    ambiguous_local_time(const local_time<_Dur> &__t, const local_info &__i)
        : ambiguous_local_time(chrono::__time_value_of(__t), __i)
    {
    }
    ambiguous_local_time(const __time_value &, const local_info &);
    ~ambiguous_local_time() noexcept override;
};
[[noreturn]] void __throw_local_time(const __time_value &, const local_info &);

// [time.zone.timezone]
enum class choose { earliest, latest };
struct __zone_data; // (the database's)
class time_zone
{
    __zone_data *__z;
    sys_info __at(const sys_seconds &) const;
    local_info __at(const local_seconds &) const;

  public:
    explicit time_zone(__zone_data *__x) noexcept : __z(__x)
    {
    }
    time_zone(time_zone &&) = default;
    time_zone &operator=(time_zone &&) = default;
    [[nodiscard]] string_view name() const noexcept;
    template <class _Dur>
    [[nodiscard]] sys_info get_info(const sys_time<_Dur> &__t) const
    {
        return __at(chrono::floor<seconds>(__t));
    }
    template <class _Dur>
    [[nodiscard]] local_info get_info(const local_time<_Dur> &__t) const
    {
        return __at(chrono::floor<seconds>(__t));
    }
    template <class _Dur>
    [[nodiscard]] sys_time<common_type_t<_Dur, seconds>>
    to_sys(const local_time<_Dur> &__t) const
    {
        const local_info __i = get_info(__t);
        if (__i.result != local_info::unique)
            chrono::__throw_local_time(chrono::__time_value_of(__t), __i);
        return sys_time<common_type_t<_Dur, seconds>>(__t.time_since_epoch() -
                                                      __i.first.offset);
    }
    template <class _Dur>
    [[nodiscard]] sys_time<common_type_t<_Dur, seconds>>
    to_sys(const local_time<_Dur> &__t, choose __c) const
    {
        const local_info __i = get_info(__t);
        if (__i.result == local_info::nonexistent)
            return __i.first.end;
        return sys_time<common_type_t<_Dur, seconds>>(
            __t.time_since_epoch() -
            (__i.result == local_info::ambiguous && __c == choose::latest
                 ? __i.second.offset
                 : __i.first.offset));
    }
    template <class _Dur>
    [[nodiscard]] local_time<common_type_t<_Dur, seconds>>
    to_local(const sys_time<_Dur> &__t) const
    {
        return local_time<common_type_t<_Dur, seconds>>(__t.time_since_epoch() +
                                                        get_info(__t).offset);
    }
    friend bool operator==(const time_zone &__x, const time_zone &__y) noexcept
    {
        return __x.name() == __y.name();
    }
    friend strong_ordering operator<=>(const time_zone &__x,
                                       const time_zone &__y) noexcept
    {
        return __x.name() <=> __y.name();
    }
};

// [time.zone.link]
class time_zone_link
{
    string __n, __t;

  public:
    time_zone_link(string &&__name, string &&__target) noexcept
        : __n(static_cast<string &&>(__name)),
          __t(static_cast<string &&>(__target))
    {
    }
    time_zone_link(time_zone_link &&) = default;
    time_zone_link &operator=(time_zone_link &&) = default;
    [[nodiscard]] string_view name() const noexcept
    {
        return __n;
    }
    [[nodiscard]] string_view target() const noexcept
    {
        return __t;
    }
    friend bool operator==(const time_zone_link &__x,
                           const time_zone_link &__y) noexcept
    {
        return __x.name() == __y.name();
    }
    friend strong_ordering operator<=>(const time_zone_link &__x,
                                       const time_zone_link &__y) noexcept
    {
        return __x.name() <=> __y.name();
    }
};

// [time.zone.leap]
class leap_second
{
    sys_seconds __d;
    seconds __v;

  public:
    constexpr leap_second(const sys_seconds &__x, const seconds &__y) noexcept
        : __d(__x), __v(__y)
    {
    }
    leap_second(const leap_second &) = default;
    leap_second &operator=(const leap_second &) = default;
    [[nodiscard]] constexpr sys_seconds date() const noexcept
    {
        return __d;
    }
    [[nodiscard]] constexpr seconds value() const noexcept
    {
        return __v;
    }
    friend constexpr bool operator==(const leap_second &__x,
                                     const leap_second &__y)
    {
        return __x.__d == __y.__d;
    }
    friend constexpr strong_ordering operator<=>(const leap_second &__x,
                                                 const leap_second &__y)
    {
        return __x.__d <=> __y.__d;
    }
#define _VXX_COMPARE(__op)                                                     \
    template <class _Dur>                                                      \
    friend constexpr bool operator __op(const leap_second &__x,                \
                                        const sys_time<_Dur> &__y)             \
    {                                                                          \
        return __x.__d __op __y;                                               \
    }                                                                          \
    template <class _Dur>                                                      \
    friend constexpr bool operator __op(const sys_time<_Dur> &__x,             \
                                        const leap_second &__y)                \
    {                                                                          \
        return __x __op __y.__d;                                               \
    }
    _VXX_COMPARE(<)
    _VXX_COMPARE(>)
    _VXX_COMPARE(<=)
    _VXX_COMPARE(>=)
#undef _VXX_COMPARE
    template <class _Dur>
    friend constexpr bool operator==(const leap_second &__x,
                                     const sys_time<_Dur> &__y)
    {
        return __x.__d == __y;
    }
    template <class _Dur>
        requires three_way_comparable_with<sys_seconds, sys_time<_Dur>>
    friend constexpr auto operator<=>(const leap_second &__x,
                                      const sys_time<_Dur> &__y)
    {
        return __x.__d <=> __y;
    }
};

// [time.zone.db]
struct tzdb {
    string version;
    vector<time_zone> zones;
    vector<time_zone_link> links;
    vector<leap_second> leap_seconds;
    [[nodiscard]] const time_zone *locate_zone(string_view) const;
    [[nodiscard]] const time_zone *current_zone() const;
};
struct __tzdb_node;
class tzdb_list
{
  public:
    __tzdb_node *__first;

    // (the library's own: there is one)
    constexpr explicit tzdb_list(__tzdb_node *__x) noexcept : __first(__x)
    {
    }
    tzdb_list(const tzdb_list &) = delete;
    tzdb_list &operator=(const tzdb_list &) = delete;
    class const_iterator
    {
        friend class tzdb_list;
        const __tzdb_node *__n = nullptr;

      public:
        using iterator_category = forward_iterator_tag;
        using value_type = tzdb;
        using difference_type = ptrdiff_t;
        using pointer = const tzdb *;
        using reference = const tzdb &;
        constexpr const_iterator() noexcept = default;
        explicit const_iterator(const __tzdb_node *__x) noexcept : __n(__x)
        {
        }
        reference operator*() const noexcept;
        pointer operator->() const noexcept
        {
            return &**this;
        }
        const_iterator &operator++() noexcept;
        const_iterator operator++(int) noexcept
        {
            const const_iterator __x = *this;
            ++*this;
            return __x;
        }
        friend bool operator==(const const_iterator &,
                               const const_iterator &) noexcept = default;
    };
    [[nodiscard]] const tzdb &front() const noexcept
    {
        return *begin();
    }
    const_iterator erase_after(const_iterator);
    [[nodiscard]] const_iterator begin() const noexcept
    {
        return const_iterator(__atomic_load_n(&__first, __ATOMIC_ACQUIRE));
    }
    [[nodiscard]] const_iterator end() const noexcept
    {
        return const_iterator();
    }
    [[nodiscard]] const_iterator cbegin() const noexcept
    {
        return begin();
    }
    [[nodiscard]] const_iterator cend() const noexcept
    {
        return end();
    }
};
[[nodiscard]] tzdb_list &get_tzdb_list();
const tzdb &reload_tzdb();
[[nodiscard]] string remote_version();
[[nodiscard]] inline const tzdb &get_tzdb()
{
    return chrono::get_tzdb_list().front();
}
[[nodiscard]] inline const time_zone *locate_zone(string_view __n)
{
    return chrono::get_tzdb().locate_zone(__n);
}
[[nodiscard]] inline const time_zone *current_zone()
{
    return chrono::get_tzdb().current_zone();
}

// [time.zone.zonedtraits]
template <class _Tp> struct zoned_traits {};
template <> struct zoned_traits<const time_zone *> {
    [[nodiscard]] static const time_zone *default_zone()
    {
        return chrono::locate_zone("UTC");
    }
    [[nodiscard]] static const time_zone *locate_zone(string_view __n)
    {
        return chrono::locate_zone(__n);
    }
};

// [time.zone.zonedtime]
template <class _Dur, class _Zone = const time_zone *> class zoned_time
{
    static_assert(__is_duration<_Dur>,
                  "a zoned_time is of a duration [time.zone.zonedtime]/2");
    using _Traits = zoned_traits<_Zone>;
    template <class, class> friend class zoned_time;

  public:
    using duration = common_type_t<_Dur, seconds>;

  private:
    _Zone __z;
    sys_time<duration> __t;

  public:
    zoned_time()
        requires requires { _Traits::default_zone(); }
        : __z(_Traits::default_zone()), __t()
    {
    }
    zoned_time(const zoned_time &) = default;
    zoned_time &operator=(const zoned_time &) = default;
    zoned_time(const sys_time<_Dur> &__x)
        requires requires { _Traits::default_zone(); }
        : __z(_Traits::default_zone()), __t(__x)
    {
    }
    explicit zoned_time(_Zone __x) : __z(static_cast<_Zone &&>(__x)), __t()
    {
    }
#define _VXX_NAMED                                                             \
    requires requires { _Zone(_Traits::locate_zone(string_view())); }
    explicit zoned_time(string_view __n) _VXX_NAMED
        : __z(_Traits::locate_zone(__n)),
          __t()
    {
    }
    template <class _Dur2>
        requires is_convertible_v<sys_time<_Dur2>, sys_time<_Dur>>
    zoned_time(const zoned_time<_Dur2, _Zone> &__x) : __z(__x.__z), __t(__x.__t)
    {
    }
    zoned_time(_Zone __x, const sys_time<_Dur> &__y)
        : __z(static_cast<_Zone &&>(__x)), __t(__y)
    {
    }
    zoned_time(string_view __n, const sys_time<_Dur> &__y) _VXX_NAMED
        : zoned_time(_Traits::locate_zone(__n), __y)
    {
    }
#define _VXX_TO_SYS(...)                                                       \
    requires requires(_Zone __a, const local_time<_Dur> &__b, choose __c) {    \
        { __a->to_sys(__VA_ARGS__) } -> convertible_to<sys_time<_Dur>>;        \
    }
    zoned_time(_Zone __x, const local_time<_Dur> &__y) _VXX_TO_SYS(__b)
        : __z(static_cast<_Zone &&>(__x)), __t(__z->to_sys(__y))
    {
    }
    zoned_time(string_view __n, const local_time<_Dur> &__y)
        requires requires(_Zone __a, const local_time<_Dur> &__b) {
            _Zone(_Traits::locate_zone(string_view()));
            { __a->to_sys(__b) } -> convertible_to<sys_time<_Dur>>;
        }
        : zoned_time(_Traits::locate_zone(__n), __y)
    {
    }
    zoned_time(_Zone __x, const local_time<_Dur> &__y, choose __c)
        _VXX_TO_SYS(__b, __c)
        : __z(static_cast<_Zone &&>(__x)), __t(__z->to_sys(__y, __c))
    {
    }
    zoned_time(string_view __n, const local_time<_Dur> &__y, choose __c)
        requires requires(_Zone __a, const local_time<_Dur> &__b) {
            _Zone(_Traits::locate_zone(string_view()));
            { __a->to_sys(__b, __c) } -> convertible_to<sys_time<_Dur>>;
        }
        : zoned_time(_Traits::locate_zone(__n), __y, __c)
    {
    }
#undef _VXX_TO_SYS
    template <class _Dur2, class _Zone2>
        requires is_convertible_v<sys_time<_Dur2>, sys_time<_Dur>>
    zoned_time(_Zone __x, const zoned_time<_Dur2, _Zone2> &__y)
        : __z(static_cast<_Zone &&>(__x)), __t(__y.__t)
    {
    }
    template <class _Dur2, class _Zone2>
        requires is_convertible_v<sys_time<_Dur2>, sys_time<_Dur>>
    zoned_time(_Zone __x, const zoned_time<_Dur2, _Zone2> &__y, choose)
        : zoned_time(static_cast<_Zone &&>(__x), __y)
    {
    }
    template <class _Dur2, class _Zone2>
        requires is_convertible_v<sys_time<_Dur2>, sys_time<_Dur>> &&
                 requires { _Zone(_Traits::locate_zone(string_view())); }
    zoned_time(string_view __n, const zoned_time<_Dur2, _Zone2> &__y)
        : zoned_time(_Traits::locate_zone(__n), __y)
    {
    }
    template <class _Dur2, class _Zone2>
        requires is_convertible_v<sys_time<_Dur2>, sys_time<_Dur>> &&
                 requires { _Zone(_Traits::locate_zone(string_view())); }
    zoned_time(string_view __n, const zoned_time<_Dur2, _Zone2> &__y, choose)
        : zoned_time(_Traits::locate_zone(__n), __y)
    {
    }
#undef _VXX_NAMED
    zoned_time &operator=(const sys_time<_Dur> &__x)
    {
        __t = __x;
        return *this;
    }
    zoned_time &operator=(const local_time<_Dur> &__x)
    {
        __t = __z->to_sys(__x);
        return *this;
    }
    [[nodiscard]] operator sys_time<duration>() const
    {
        return __t;
    }
    [[nodiscard]] explicit operator local_time<duration>() const
    {
        return get_local_time();
    }
    [[nodiscard]] _Zone get_time_zone() const
    {
        return __z;
    }
    [[nodiscard]] local_time<duration> get_local_time() const
    {
        return __z->to_local(__t);
    }
    [[nodiscard]] sys_time<duration> get_sys_time() const
    {
        return __t;
    }
    [[nodiscard]] sys_info get_info() const
    {
        return __z->get_info(__t);
    }
};
using zoned_seconds = zoned_time<seconds>;
template <class _Zone>
using __zone_of = conditional_t<__is_convertible(_Zone, string_view),
                                const time_zone *, remove_cvref_t<_Zone>>;
zoned_time() -> zoned_time<seconds>;
template <class _Dur>
zoned_time(sys_time<_Dur>) -> zoned_time<common_type_t<_Dur, seconds>>;
template <class _Zone>
zoned_time(_Zone &&) -> zoned_time<seconds, __zone_of<_Zone>>;
template <class _Zone, class _Dur>
zoned_time(_Zone &&, sys_time<_Dur>)
    -> zoned_time<common_type_t<_Dur, seconds>, __zone_of<_Zone>>;
template <class _Zone, class _Dur>
zoned_time(_Zone &&, local_time<_Dur>, choose = choose::earliest)
    -> zoned_time<common_type_t<_Dur, seconds>, __zone_of<_Zone>>;
template <class _Dur, class _Zone, class _Zone2>
zoned_time(_Zone &&, zoned_time<_Dur, _Zone2>, choose = choose::earliest)
    -> zoned_time<common_type_t<_Dur, seconds>, __zone_of<_Zone>>;

template <class _Dur1, class _Dur2, class _Zone>
bool operator==(const zoned_time<_Dur1, _Zone> &__x,
                const zoned_time<_Dur2, _Zone> &__y)
{
    return __x.get_time_zone() == __y.get_time_zone() &&
           __x.get_sys_time() == __y.get_sys_time();
}

} // namespace chrono
} // namespace __v1
} // namespace std

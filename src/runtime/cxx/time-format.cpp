// How <chrono>'s types are written [time.format].
#include <__v/time_zone.h>
#include <chrono>
#include <format>
#include <iterator>
#include <locale>
#include <sstream>
#include <time.h>

namespace std
{
inline namespace __v1
{
namespace chrono
{

static constexpr const char *days_of_week[] = {
    "Sunday",   "Monday", "Tuesday", "Wednesday",
    "Thursday", "Friday", "Saturday"};
static constexpr const char *months_of_year[] = {
    "January", "February", "March",     "April",   "May",      "June",
    "July",    "August",   "September", "October", "November", "December"};

namespace
{
// A value in the parts that conversions write
struct Parts {
    static constexpr unsigned none = 255;
    bool negative = false;
    long year = 0;
    unsigned month = 0, day = 0, weekday = 0;
    int of_year = -1; // from 0; -1: of no date
    long days = 0;    // (of a duration)
    long hour = 0;
    int minute = 0, second = 0;
    unsigned width = 0; // of the fraction
    long fraction = 0;

    void set_date(long n)
    {
        // (years of 400 have the same calendar)
        const long era = (n >= 0 ? n : n - 146096) / 146097;
        const sys_days t(chrono::days(static_cast<int>(n - era * 146097)));
        const year_month_day d(t);
        year = static_cast<int>(d.year()) + era * 400;
        month = static_cast<unsigned>(d.month());
        day = static_cast<unsigned>(d.day());
        weekday = chrono::weekday(t).c_encoding();
        of_year = (t - sys_days(d.year() / 1 / 1)).count();
    }
    void set_time(long n)
    {
        hour = n / 3600;
        minute = static_cast<int>(n / 60 % 60);
        second = static_cast<int>(n % 60);
    }
    explicit Parts(const __time_value &);
};
} // namespace

// the whole seconds of a value, and the rest in a fraction of so many digits
static long seconds_of(const __time_value &v, bool absolute, Parts &p)
{
    p.width = __fraction_digits(v.__den);
    const long unit = __power_of_ten(p.width);
    if (v.__r >= __time_rep::__float) {
        long double x = v.__d * static_cast<long double>(v.__num) /
                        static_cast<long double>(v.__den);
        if (absolute && x < 0)
            x = -x;
        auto n = static_cast<long>(x);
        if (static_cast<long double>(n) > x)
            --n;
        p.fraction = static_cast<long>((x - static_cast<long double>(n)) *
                                       static_cast<long double>(unit));
        return n;
    }
    __int128 x =
        v.__r == __time_rep::__natural ? static_cast<__int128>(v.__u) : v.__n;
    if (absolute && x < 0)
        x = -x;
    x *= v.__num;
    __int128 n = x / v.__den;
    __int128 rest = x % v.__den;
    if (rest < 0) {
        --n;
        rest += v.__den;
    }
    p.fraction = static_cast<long>(rest * unit / v.__den);
    return static_cast<long>(n);
}
static bool is_negative(const __time_value &v)
{
    return v.__r == __time_rep::__integer ? v.__n < 0
           : v.__r == __time_rep::__natural
               ? false
               : static_cast<bool>(__builtin_signbit(v.__d));
}

Parts::Parts(const __time_value &v)
{
    if (v.__k < __time_kind::__hh_mm_ss) {
        year = v.__year;
        month = v.__month;
        day = v.__day;
        weekday = v.__weekday;
        const chrono::year y(v.__year);
        const chrono::month m(v.__month);
        const chrono::weekday w(v.__weekday);
        switch (v.__k) {
        case __time_kind::__year_month_day:
        case __time_kind::__year_month_day_last: {
            const year_month_day d(y, m, chrono::day(v.__day));
            weekday = none;
            if (d.ok())
                set_date(sys_days(d).time_since_epoch().count());
            return;
        }
        case __time_kind::__year_month_weekday: {
            const year_month_weekday d(y, m, w[v.__index]);
            if (d.ok())
                set_date(sys_days(d).time_since_epoch().count());
            return;
        }
        case __time_kind::__year_month_weekday_last: {
            const year_month_weekday_last d(y, m, w[last]);
            if (d.ok())
                set_date(sys_days(d).time_since_epoch().count());
            return;
        }
        default:
            return;
        }
    }
    if (v.__info)
        return;
    const bool span =
        v.__k == __time_kind::__hh_mm_ss || v.__k == __time_kind::__duration;
    negative = span && is_negative(v);
    long n = seconds_of(v, span, *this);
    if (span) {
        days = n / 86400;
        set_time(v.__k == __time_kind::__duration ? n % 86400 : n);
        return;
    }
    bool leap = false;
    if (v.__k == __time_kind::__utc_time) {
        const leap_second_info i = __leap_info(utc_seconds(seconds(n)));
        n -= i.elapsed.count();
        leap = i.is_leap_second;
    } else if (v.__k == __time_kind::__tai_time) {
        n -= 4383 * 86400L; // since 1958-01-01
    } else if (v.__k == __time_kind::__gps_time) {
        n += 3657 * 86400L; // since 1980-01-06
    }
    const long d = (n >= 0 ? n : n - 86399) / 86400;
    set_date(d);
    set_time(n - d * 86400);
    second += leap;
}

// the year that the week of a date is of, and its number there, from ISO 8601
static int iso_week(const Parts &p, long &year)
{
    const int from_monday = static_cast<int>((p.weekday + 6) % 7);
    // (a week is of the year that its Thursday is in)
    int thursday = p.of_year - from_monday + 3;
    const auto length = [](long y) {
        return 365 + (y % 4 == 0 && (y % 100 != 0 || y % 400 == 0));
    };
    year = p.year;
    if (thursday < 0) {
        --year;
        thursday += length(year);
    } else if (thursday >= length(year)) {
        thursday -= length(year);
        ++year;
    }
    return thursday / 7 + 1;
}

namespace
{
template <class Ch> class Writer
{
    const __time_value &v_;
    const Parts p_;
    const locale &l_;

  public:
    basic_string<Ch> out;

    Writer(const __time_value &v, const locale &l) : v_(v), p_(v), l_(l)
    {
    }
    void put(const char *s)
    {
        for (; *s; ++s)
            out += static_cast<Ch>(*s);
    }
    void put(const string &s)
    {
        for (const char c : s)
            out += static_cast<Ch>(c);
    }
    // at least so many digits, after the sign
    void number(long n, int width, char fill = '0')
    {
        char text[24];
        char *q = text + sizeof text;
        unsigned long u = static_cast<unsigned long>(n);
        if (n < 0)
            u = -u;
        for (; u || width > 0; u /= 10, --width)
            *--q = u || q == text + sizeof text
                       ? static_cast<char>('0' + u % 10)
                       : fill;
        if (n < 0)
            *--q = '-';
        for (; q != text + sizeof text; ++q)
            out += static_cast<Ch>(*q);
    }
    void value(const __format_value<Ch> &x, const __format_spec &f)
    {
        __format_sink_to<back_insert_iterator<basic_string<Ch>>, Ch> s(
            back_inserter(out));
        __format_one(s, x, f, static_cast<const __format_value<Ch> *>(nullptr),
                     0, &l_);
        s.__empty();
    }
    // %Q; or as a stream writes it
    void count(bool absolute, const __format_spec &f)
    {
        __format_value<Ch> x;
        const bool minus = absolute && is_negative(v_);
        switch (v_.__r) {
        case __time_rep::__integer:
            if (minus) {
                x.__k = __format_kind::__unsigned_long_long;
                x.__ul = -static_cast<unsigned long>(v_.__n);
            } else {
                x.__k = __format_kind::__long_long;
                x.__l = v_.__n;
            }
            break;
        case __time_rep::__natural:
            x.__k = __format_kind::__unsigned_long_long;
            x.__ul = v_.__u;
            break;
        case __time_rep::__float:
            x.__k = __format_kind::__float;
            x.__f = static_cast<float>(minus ? -v_.__d : v_.__d);
            break;
        case __time_rep::__double:
            x.__k = __format_kind::__double;
            x.__d = static_cast<double>(minus ? -v_.__d : v_.__d);
            break;
        case __time_rep::__long_double:
            x.__k = __format_kind::__long_double;
            x.__ld = minus ? -v_.__d : v_.__d;
            break;
        case __time_rep::__text:
            out.append(static_cast<const Ch *>(v_.__text), v_.__text_size);
            return;
        }
        value(x, f);
    }
    // [time.duration.io]/1
    void unit()
    {
        static constexpr struct {
            long num, den;
            const char *name;
        } names[] = {{1, 1000000000000000000, "as"},
                     {1, 1000000000000000, "fs"},
                     {1, 1000000000000, "ps"},
                     {1, 1000000000, "ns"},
                     {1, 1000, "ms"},
                     {1, 100, "cs"},
                     {1, 10, "ds"},
                     {1, 1, "s"},
                     {10, 1, "das"},
                     {100, 1, "hs"},
                     {1000, 1, "ks"},
                     {1000000, 1, "Ms"},
                     {1000000000, 1, "Gs"},
                     {1000000000000, 1, "Ts"},
                     {1000000000000000, 1, "Ps"},
                     {1000000000000000000, 1, "Es"},
                     {60, 1, "min"},
                     {3600, 1, "h"},
                     {86400, 1, "d"}};
        if (v_.__num == 1 && v_.__den == 1000000) {
            if constexpr (sizeof(Ch) == 1)
                put("\xc2\xb5s");
            else
                out += L"\u00b5s";
            return;
        }
        for (const auto &x : names)
            if (x.num == v_.__num && x.den == v_.__den)
                return put(x.name);
        put("[");
        number(v_.__num, 1);
        if (v_.__den != 1) {
            put("/");
            number(v_.__den, 1);
        }
        put("]s");
    }

    // what the locale writes
    void facet(char conversion, char modifier)
    {
        tm t{};
        t.tm_year = static_cast<int>(p_.year - 1900);
        t.tm_mon = static_cast<int>(p_.month) - 1;
        t.tm_mday = static_cast<int>(p_.day);
        t.tm_wday = static_cast<int>(p_.weekday);
        t.tm_yday = p_.of_year < 0 ? 0 : p_.of_year;
        t.tm_hour = static_cast<int>(p_.hour);
        t.tm_min = p_.minute;
        t.tm_sec = p_.second;
        t.tm_zone = "";
        basic_ostringstream<Ch> s;
        use_facet<time_put<Ch>>(l_).put(ostreambuf_iterator<Ch>(s.rdbuf()), s,
                                        Ch(' '), &t, conversion, modifier);
        out += s.str();
    }
    void fraction()
    {
        if (!p_.width)
            return;
        out += use_facet<numpunct<Ch>>(l_).decimal_point();
        number(p_.fraction, static_cast<int>(p_.width));
    }
    void date_needed() const
    {
        if (p_.of_year < 0)
            __throw_format_error("a conversion of a time needs a valid date");
    }
    void one(char c, char modifier)
    {
        const bool names = l_.__is_classic();
        const long hour12 = p_.hour % 12 ? p_.hour % 12 : 12;
        switch (c) {
        case 'n':
            put("\n");
            return;
        case 't':
            put("\t");
            return;
        case '%':
            put("%");
            return;
        case 'q':
            unit();
            return;
        case 'Q':
            count(true, {});
            return;
        case 'z': {
            if (!v_.__offset && v_.__k == __time_kind::__zoned_format)
                __throw_format_error("a local time has no offset for %z");
            long n = v_.__offset ? v_.__offset->count() : 0;
            put(n < 0 ? "-" : "+");
            n = (n < 0 ? -n : n) / 60;
            number(n / 60, 2);
            if (modifier)
                put(":");
            number(n % 60, 2);
            return;
        }
        case 'Z':
            if (v_.__abbreviation)
                put(*v_.__abbreviation);
            else if (v_.__k == __time_kind::__zoned_format)
                __throw_format_error("a local time has no abbreviation for %Z");
            else
                put(v_.__k == __time_kind::__tai_time   ? "TAI"
                    : v_.__k == __time_kind::__gps_time ? "GPS"
                                                        : "UTC");
            return;
        case 'a':
        case 'A':
            if (p_.weekday > 6)
                __throw_format_error("the name of a weekday needs a valid one");
            if (!names)
                break;
            put(string(days_of_week[p_.weekday], 0, c == 'a' ? 3 : 9).c_str());
            return;
        case 'b':
        case 'B':
        case 'h':
            if (p_.month < 1 || p_.month > 12)
                __throw_format_error("the name of a month needs a valid one");
            if (!names)
                break;
            put(string(months_of_year[p_.month - 1], 0, c == 'B' ? 9 : 3)
                    .c_str());
            return;
        case 'j':
            if (v_.__k == __time_kind::__duration)
                return number(p_.days, 1);
            date_needed();
            number(p_.of_year + 1, 3);
            return;
        case 'u':
        case 'w':
            if (p_.weekday > 6 && v_.__k >= __time_kind::__year_month_day)
                __throw_format_error("the number of a weekday needs a valid "
                                     "one");
            break;
        case 'U':
        case 'V':
        case 'W':
        case 'g':
        case 'G':
        case 'c':
        case 'x':
            date_needed();
            break;
        case 'S':
            if (modifier)
                facet('S', modifier);
            else
                number(p_.second, 2);
            fraction();
            return;
        case 'T':
            one('R', 0);
            put(":");
            one('S', 0);
            return;
        default:
            break;
        }
        if (modifier)
            return facet(c, modifier);
        long year = 0;
        switch (c) {
        case 'C': // (a 0 comes before one digit: -1 is two characters)
            number((p_.year >= 0 ? p_.year : p_.year - 99) / 100,
                   p_.year < 0 ? 1 : 2);
            return;
        case 'd':
            number(p_.day, 2);
            return;
        case 'e':
            number(p_.day, 2, ' ');
            return;
        case 'D':
            one('m', 0);
            put("/");
            one('d', 0);
            put("/");
            one('y', 0);
            return;
        case 'F':
            one('Y', 0);
            put("-");
            one('m', 0);
            put("-");
            one('d', 0);
            return;
        case 'g':
            iso_week(p_, year);
            number((year < 0 ? -year : year) % 100, 2);
            return;
        case 'G':
            iso_week(p_, year);
            number(year, 4);
            return;
        case 'H':
            number(p_.hour, 2);
            return;
        case 'I':
            number(hour12, 2);
            return;
        case 'm':
            number(p_.month, 2);
            return;
        case 'M':
            number(p_.minute, 2);
            return;
        case 'R':
            number(p_.hour, 2);
            put(":");
            number(p_.minute, 2);
            return;
        case 'u':
            number((p_.weekday + 6) % 7 + 1, 1);
            return;
        case 'w':
            number(p_.weekday, 1);
            return;
        case 'U':
            number((p_.of_year + 7 - static_cast<int>(p_.weekday)) / 7, 2);
            return;
        case 'W':
            number((p_.of_year + 7 - static_cast<int>((p_.weekday + 6) % 7)) /
                       7,
                   2);
            return;
        case 'V':
            number(iso_week(p_, year), 2);
            return;
        case 'y':
            number((p_.year < 0 ? -p_.year : p_.year) % 100, 2);
            return;
        case 'Y':
            number(p_.year, 4);
            return;
        case 'p':
            if (names)
                return put(p_.hour % 24 < 12 ? "AM" : "PM");
            break;
        default: // c, r, x, X
            break;
        }
        facet(c, 0);
    }
    void all(const Ch *b, const Ch *e)
    {
        bool sign = p_.negative;
        for (; b != e; ++b) {
            if (*b != Ch('%')) {
                out += *b;
                continue;
            }
            if (sign)
                put("-");
            sign = false;
            char modifier = 0;
            if (++b != e && (*b == Ch('E') || *b == Ch('O')))
                modifier = static_cast<char>(*b++);
            if (b == e)
                return;
            one(static_cast<char>(*b), modifier);
        }
    }

    // ---- without chrono-specs: what operator<< writes ----

    void year_part()
    {
        number(v_.__year, 4);
        if (v_.__year == -32768)
            put(" is not a valid year");
    }
    // (%b or %a of a value that has no more: a date that is none has both still)
    void name_part(const __time_value &v, char conversion)
    {
        Writer o(v, l_);
        o.one(conversion, 0);
        out += o.out;
    }
    void month_part()
    {
        if (v_.__month >= 1 && v_.__month <= 12) {
            __time_value m{__time_kind::__month};
            m.__month = v_.__month;
            return name_part(m, 'b');
        }
        number(v_.__month, 1);
        put(" is not a valid month");
    }
    void day_part()
    {
        number(v_.__day, 2);
        if (v_.__day < 1 || v_.__day > 31)
            put(" is not a valid day");
    }
    void weekday_part()
    {
        if (v_.__weekday > 6) {
            number(v_.__weekday, 1);
            put(" is not a valid weekday");
        } else {
            __time_value w{__time_kind::__weekday};
            w.__weekday = v_.__weekday;
            name_part(w, 'a');
        }
    }
    void index_part(bool last_one)
    {
        put("[");
        if (last_one) {
            put("last");
        } else {
            number(v_.__index, 1);
            if (v_.__index < 1 || v_.__index > 5)
                put(" is not a valid index");
        }
        put("]");
    }
    void info_part(const sys_info &i)
    {
        const auto time = [&](const __time_value &x, const char *f) {
            Writer o(x, l_);
            basic_string<Ch> wide;
            for (; *f; ++f)
                wide += static_cast<Ch>(*f);
            o.all(wide.data(), wide.data() + wide.size());
            out += o.out;
        };
        put("[");
        time(__time_value_of(i.begin), "%F %T");
        put(", ");
        time(__time_value_of(i.end), "%F %T");
        put(") ");
        time(__time_value_of(hh_mm_ss<seconds>(i.offset)), "%T");
        put(" ");
        number(i.save.count(), 1);
        put("min \"");
        put(i.abbrev);
        put("\"");
    }
    void whole(int precision)
    {
        switch (v_.__k) {
        case __time_kind::__none:
            return;
        case __time_kind::__day:
            return day_part();
        case __time_kind::__month:
            return month_part();
        case __time_kind::__year:
            return year_part();
        case __time_kind::__weekday:
            return weekday_part();
        case __time_kind::__weekday_indexed:
        case __time_kind::__weekday_last:
            weekday_part();
            return index_part(v_.__k == __time_kind::__weekday_last);
        case __time_kind::__month_day:
            month_part();
            put("/");
            return day_part();
        case __time_kind::__month_day_last:
            month_part();
            return put("/last");
        case __time_kind::__year_month_day_last:
            year_part();
            put("/");
            month_part();
            return put("/last");
        case __time_kind::__month_weekday:
        case __time_kind::__month_weekday_last:
            month_part();
            put("/");
            weekday_part();
            return index_part(v_.__k == __time_kind::__month_weekday_last);
        case __time_kind::__year_month:
            year_part();
            put("/");
            return month_part();
        case __time_kind::__year_month_weekday:
        case __time_kind::__year_month_weekday_last:
            year_part();
            put("/");
            month_part();
            put("/");
            weekday_part();
            return index_part(v_.__k == __time_kind::__year_month_weekday_last);
        case __time_kind::__year_month_day:
            one('F', 0);
            if (p_.of_year < 0)
                put(" is not a valid date");
            return;
        case __time_kind::__hh_mm_ss:
            if (p_.negative)
                put("-");
            return one('T', 0);
        case __time_kind::__duration: {
            __format_spec f;
            f.__local = true;
            if (v_.__r >= __time_rep::__float) {
                f.__type = 'g';
                f.__precision = precision;
            }
            count(false, f);
            return unit();
        }
        case __time_kind::__sys_info:
            return info_part(*static_cast<const sys_info *>(v_.__info));
        case __time_kind::__local_info: {
            const auto &i = *static_cast<const local_info *>(v_.__info);
            switch (i.result) {
            case local_info::unique:
                put("unique");
                break;
            case local_info::nonexistent:
                put("non-existent");
                break;
            case local_info::ambiguous:
                put("ambiguous");
                break;
            default:
                put("unspecified result (");
                number(i.result, 1);
                put(")");
            }
            put(": {");
            info_part(i.first);
            put(", ");
            info_part(i.second);
            return put("}");
        }
        default:
            one('F', 0);
            // (a point of days or longer is a date)
            if (v_.__den != 1 || v_.__num % 86400 ||
                v_.__k == __time_kind::__utc_time ||
                v_.__k == __time_kind::__tai_time ||
                v_.__k == __time_kind::__gps_time ||
                v_.__k == __time_kind::__file_time) {
                put(" ");
                one('T', 0);
            }
            if (v_.__k == __time_kind::__zoned_time) {
                put(" ");
                one('Z', 0);
            }
        }
    }
};
} // namespace

template <class Ch>
basic_string<Ch> __time_text(const __time_value &v, const Ch *b, const Ch *e,
                             const locale &l, int precision)
{
    Writer<Ch> w(v, l);
    if (b == e)
        w.whole(precision);
    else
        w.all(b, e);
    return static_cast<basic_string<Ch> &&>(w.out);
}
template <class Ch>
basic_string<Ch> __duration_text(const __time_value &v, const ios_base &o)
{
    basic_ostringstream<Ch> s;
    s.flags(o.flags());
    s.imbue(o.getloc());
    s.precision(o.precision());
    switch (v.__r) {
    case __time_rep::__integer:
        s << v.__n;
        break;
    case __time_rep::__natural:
        s << v.__u;
        break;
    default:
        s << v.__d;
    }
    Writer<Ch> w(v, locale::classic());
    w.unit();
    return s.str() + w.out;
}
template <class Ch>
void __time_put(__format_sink<Ch> &s, const __time_value &v,
                const __format_spec &spec, const Ch *b, const Ch *e,
                const __format_value<Ch> *args, size_t n, const locale *l)
{
    __format_spec f = spec;
    const locale here = !f.__local ? locale::classic() : l ? *l : locale();
    int precision = f.__precision < 0 ? 6 : f.__precision;
    if (f.__precision_arg >= 0)
        precision = __format_size_of(args, n, f.__precision_arg);
    f.__precision = f.__precision_arg = -1;
    f.__local = false;
    const basic_string<Ch> text = __time_text(v, b, e, here, precision);
    __format_value<Ch> x;
    x.__k = __format_kind::__string;
    x.__t = {text.data(), text.size()};
    __format_one(s, x, f, args, n, nullptr);
}

#define INSTANCES(Ch)                                                          \
    template basic_string<Ch> __time_text(const __time_value &, const Ch *,    \
                                          const Ch *, const locale &, int);    \
    template basic_string<Ch> __duration_text(const __time_value &,            \
                                              const ios_base &);               \
    template void __time_put(__format_sink<Ch> &, const __time_value &,        \
                             const __format_spec &, const Ch *, const Ch *,    \
                             const __format_value<Ch> *, size_t,               \
                             const locale *);
INSTANCES(char)
INSTANCES(wchar_t)

} // namespace chrono
} // namespace __v1
} // namespace std

// How <chrono>'s types are read [time.parse].
//
// The names of months and weekdays are those of the stream's locale; %c, %r, %x and %X are read as "C" writes them.
#include <__v/time_read.h>
#include <__v/time_zone.h>
#include <chrono>
#include <format>
#include <__v/time_formatter.h>
#include <istream>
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

namespace
{
// A field that is read twice has to be the same
struct Field {
    int value = 0;
    bool there = false;
    bool set(int v)
    {
        if (there)
            return v == value;
        value = v;
        return there = true;
    }
};

template <class Ch> class Reader
{
    using Traits = char_traits<Ch>;
    basic_istream<Ch> &in_;
    basic_streambuf<Ch> &b_;
    const locale here_ = in_.getloc();
    const __time_kind kind_;
    const unsigned digits_;

  public:
    bool end = false;
    basic_string<Ch> zone;
    Field year, short_year, century, iso_year, short_iso_year, month, day,
        weekday, of_year, sunday_week, monday_week, iso_week, hour, hour12,
        afternoon, minute, second, offset;
    long fraction = 0;
    bool timed = false; // it has read a part of a time of day

    Reader(basic_istream<Ch> &i, __time_kind k, unsigned digits)
        : in_(i), b_(*i.rdbuf()), kind_(k), digits_(digits)
    {
    }
    // the next character; 0 at the end
    Ch peek()
    {
        const typename Traits::int_type c = b_.sgetc();
        if (!Traits::eq_int_type(c, Traits::eof()))
            return Traits::to_char_type(c);
        end = true;
        return Ch();
    }
    bool takes(Ch c)
    {
        if (peek() != c || end)
            return false;
        b_.sbumpc();
        return true;
    }
    bool is_space(Ch c) const
    {
        return use_facet<ctype<Ch>>(here_).is(ctype_base::space, c);
    }
    bool is_digit(Ch c) const
    {
        return c >= Ch('0') && c <= Ch('9');
    }
    void spaces()
    {
        while (is_space(peek()) && !end)
            b_.sbumpc();
    }
    bool number(Field &f, int width, int low, int high, bool sign = false)
    {
        const bool minus = sign && width > 1 && peek() == Ch('-');
        if (minus || (sign && width > 1 && peek() == Ch('+'))) {
            b_.sbumpc();
            --width;
        }
        long n = 0;
        int seen = 0;
        for (; seen != width && is_digit(peek()); ++seen) {
            n = n * 10 + (peek() - Ch('0'));
            if (n > high)
                return false;
            b_.sbumpc();
        }
        if (minus)
            n = -n;
        return seen && n >= low && f.set(static_cast<int>(n));
    }
    // %S: with a fraction when the type has one
    bool seconds(int width)
    {
        timed = true;
        if (!digits_)
            return number(second, width ? width : 2, 0, 60);
        int left = width ? width : static_cast<int>(digits_) + 3;
        long n = 0;
        int seen = 0;
        for (; seen != 2 && left && is_digit(peek()); ++seen, --left) {
            n = n * 10 + (peek() - Ch('0'));
            b_.sbumpc();
        }
        if (!seen || n > 60)
            return false;
        unsigned k = 0;
        if (left && takes(use_facet<numpunct<Ch>>(here_).decimal_point()))
            for (--left; left && k != digits_ && is_digit(peek());
                 ++k, --left) {
                fraction = fraction * 10 + (peek() - Ch('0'));
                b_.sbumpc();
            }
        for (; k != digits_; ++k)
            fraction *= 10;
        return second.set(static_cast<int>(n));
    }
    // one of the locale's names, full or not, whatever the case of its letters
    bool name(Field &f, bool months)
    {
        const auto &letters = use_facet<ctype<Ch>>(here_);
        basic_string<Ch> all[24];
        const int n = months ? 12 : 7;
        for (int i = 0; i != 2 * n; ++i) {
            tm t{};
            t.tm_mday = 1;
            (months ? t.tm_mon : t.tm_wday) = i % n;
            basic_ostringstream<Ch> s;
            use_facet<time_put<Ch>>(here_).put(
                ostreambuf_iterator<Ch>(s.rdbuf()), s, Ch(' '), &t,
                months ? (i < n ? 'B' : 'b') : (i < n ? 'A' : 'a'));
            all[i] = s.str();
            letters.tolower(all[i].data(), all[i].data() + all[i].size());
        }
        // (the longest that the characters are)
        int found = -1;
        unsigned may = (1u << 2 * n) - 1;
        for (size_t k = 0; may; ++k) {
            for (int i = 2 * n; i--;)
                if (may >> i & 1 && all[i].size() == k) {
                    found = i % n;
                    may &= ~(1u << i);
                }
            const Ch c = letters.tolower(peek());
            unsigned on = 0;
            for (int i = 0; !end && i != 2 * n; ++i)
                if (may >> i & 1 && all[i][k] == c)
                    on |= 1u << i;
            may = on;
            if (on) {
                found = -1;
                b_.sbumpc();
            }
        }
        return found >= 0 && f.set(found + months);
    }
    bool noon()
    {
        timed = true;
        const auto &letters = use_facet<ctype<Ch>>(here_);
        const Ch c = letters.tolower(peek());
        if (end || (c != Ch('a') && c != Ch('p')))
            return false;
        b_.sbumpc();
        if (letters.tolower(peek()) != Ch('m') || end)
            return false;
        b_.sbumpc();
        return afternoon.set(c == Ch('p'));
    }
    // [+|-]hh[mm], or with a modifier [+|-]h[h][:mm]
    bool zone_offset(bool colon)
    {
        const bool minus = takes(Ch('-'));
        if (!minus)
            takes(Ch('+'));
        int minute = 0;
        int n = 0;
        int seen = 0;
        for (; seen != 2 && is_digit(peek()); ++seen, b_.sbumpc())
            n = n * 10 + (peek() - Ch('0'));
        if (!seen || (seen == 1 && !colon))
            return false;
        if (colon ? takes(Ch(':')) : is_digit(peek())) {
            seen = 0;
            for (; seen != 2 && is_digit(peek()); ++seen, b_.sbumpc())
                minute = minute * 10 + (peek() - Ch('0'));
            if (seen != 2 || minute > 59)
                return false;
        }
        n = n * 60 + minute;
        return offset.set(minus ? -n : n);
    }
    bool zone_name()
    {
        zone.clear();
        for (;;) {
            const Ch c = peek();
            if (end || !(is_digit(c) || (c >= Ch('a') && c <= Ch('z')) ||
                         (c >= Ch('A') && c <= Ch('Z')) || c == Ch('_') ||
                         c == Ch('/') || c == Ch('-') || c == Ch('+')))
                return !zone.empty();
            zone += c;
            b_.sbumpc();
        }
    }
    bool each(const char *conversions, const char *between)
    {
        for (; *conversions; ++conversions) {
            if (!one(*conversions, 0, 0))
                return false;
            if (*between) {
                if (*between == ' ')
                    spaces();
                else if (!takes(static_cast<Ch>(*between)))
                    return false;
                ++between;
            }
        }
        return true;
    }
    bool one(char c, char modifier, int width)
    {
        const unsigned needs = __time_needs(c, modifier);
        if (needs == ~0u || needs == __time_has::__count)
            return false;
        // ([time.parse]/11; an offset and a name are a caller's to take)
        if ((needs & ~(__time_parts(kind_) | __time_has::__zone)) &&
            !(c == 'j' && kind_ == __time_kind::__duration))
            return false;
        const auto wide = [&](int n) { return width ? width : n; };
        switch (c) {
        case '%':
            return takes(Ch('%'));
        case 'n': {
            const bool is = is_space(peek()) && !end;
            if (is)
                b_.sbumpc();
            return is;
        }
        case 't':
            if (is_space(peek()) && !end)
                b_.sbumpc();
            return true;
        case 'a':
        case 'A':
            return name(weekday, false);
        case 'b':
        case 'B':
        case 'h':
            return name(month, true);
        case 'c':
            return each("abeTY", "    ");
        case 'C':
            return number(century, wide(2), -99, 99, true);
        case 'd':
        case 'e':
            return number(day, wide(2), 1, 31);
        case 'D':
        case 'x':
            return each("mdy", "//");
        case 'F':
            return one('Y', 0, width) && takes(Ch('-')) && one('m', 0, 0) &&
                   takes(Ch('-')) && one('d', 0, 0);
        case 'g':
            return number(short_iso_year, wide(2), 0, 99);
        case 'G':
            return number(iso_year, wide(4), -32767, 32767, true);
        case 'H':
            timed = true;
            return number(hour, wide(2), 0, 23);
        case 'I':
            timed = true;
            return number(hour12, wide(2), 1, 12);
        case 'j':
            if (kind_ == __time_kind::__duration)
                return number(of_year, wide(3), 0, __INT_MAX__);
            return number(of_year, wide(3), 1, 366);
        case 'm':
            return number(month, wide(2), 1, 12);
        case 'M':
            timed = true;
            return number(minute, wide(2), 0, 59);
        case 'p':
            return noon();
        case 'r':
            return each("IMSp", ":: ");
        case 'R':
            return each("HM", ":");
        case 'S':
            return seconds(width);
        case 'T':
        case 'X':
            return each("HMS", "::");
        case 'u': {
            Field f;
            return number(f, wide(1), 1, 7) && weekday.set(f.value % 7);
        }
        case 'w':
            return number(weekday, wide(1), 0, 6);
        case 'U':
            return number(sunday_week, wide(2), 0, 53);
        case 'V':
            return number(iso_week, wide(2), 1, 53);
        case 'W':
            return number(monday_week, wide(2), 0, 53);
        case 'y':
            return number(short_year, wide(2), 0, 99);
        case 'Y':
            return number(year, wide(4), -32767, 32767, true);
        case 'z':
            return zone_offset(modifier != 0);
        default: // Z
            return zone_name();
        }
    }
    bool all(const Ch *f)
    {
        for (; *f; ++f) {
            if (is_space(*f)) {
                spaces();
                continue;
            }
            if (*f != Ch('%')) {
                if (!takes(*f))
                    return false;
                continue;
            }
            ++f;
            int width = 0;
            for (; is_digit(*f) && width < 1000; ++f)
                width = width * 10 + (*f - Ch('0'));
            char modifier = 0;
            if (*f == Ch('E') || *f == Ch('O'))
                modifier = static_cast<char>(*f++);
            if (*f <= Ch(' ') || *f > Ch('~') ||
                !one(static_cast<char>(*f), modifier, width))
                return false;
        }
        return true;
    }

    // ---- what the fields say together; false: nothing, or two things ----

    bool find_year()
    {
        if (!short_year.there && !century.there)
            return year.there;
        const int y = short_year.value;
        const int whole = century.there ? century.value * 100 + y
                          : y < 69      ? 2000 + y
                                        : 1900 + y;
        if (!year.there)
            return year.set(whole);
        // (beside %Y they say less)
        const int positive = year.value < 0 ? -year.value : year.value;
        return (!short_year.there || positive % 100 == y) &&
               (!century.there ||
                century.value ==
                    (year.value - (year.value < 0 ? 99 : 0)) / 100);
    }
    bool same_date(const sys_days &t)
    {
        const year_month_day d(t);
        return year.set(static_cast<int>(d.year())) &&
               month.set(static_cast<int>(static_cast<unsigned>(d.month()))) &&
               day.set(static_cast<int>(static_cast<unsigned>(d.day())));
    }
    bool find_date()
    {
        const bool has_year = find_year();
        if (!has_year && (year.there || short_year.there || century.there))
            return false;
        if (has_year) {
            const chrono::year y(year.value);
            const sys_days first = y / January / 1;
            if (of_year.there) {
                if (of_year.value > 365 + y.is_leap() ||
                    !same_date(first + chrono::days(of_year.value - 1)))
                    return false;
            }
            for (const bool monday : {false, true}) {
                const Field &week = monday ? monday_week : sunday_week;
                if (!week.there || !weekday.there)
                    continue;
                const chrono::weekday start(monday);
                const chrono::weekday w(static_cast<unsigned>(weekday.value));
                const sys_days one = first + (start - chrono::weekday(first));
                const sys_days t =
                    one + chrono::days((week.value - 1) * 7) + (w - start);
                if (!same_date(t))
                    return false;
            }
        }
        if (short_iso_year.there && !iso_year.there)
            iso_year.set(short_iso_year.value +
                         (short_iso_year.value < 69 ? 2000 : 1900));
        if (iso_year.there && iso_week.there && weekday.there) {
            // (week 1 has January 4)
            const sys_days fourth = chrono::year(iso_year.value) / January / 4;
            const sys_days one = fourth - (chrono::weekday(fourth) - Monday);
            const chrono::weekday w(static_cast<unsigned>(weekday.value));
            if (!same_date(one + chrono::days((iso_week.value - 1) * 7) +
                           (w - Monday)))
                return false;
        }
        if (!year.there || !month.there || !day.there)
            return false;
        const year_month_day d(
            chrono::year(year.value),
            chrono::month(static_cast<unsigned>(month.value)),
            chrono::day(static_cast<unsigned>(day.value)));
        return d.ok() &&
               (!weekday.there || chrono::weekday(d).c_encoding() ==
                                      static_cast<unsigned>(weekday.value));
    }
    bool find_hour()
    {
        if (hour12.there) {
            if (hour.there)
                return hour.value % 12 == hour12.value % 12 &&
                       (!afternoon.there ||
                        afternoon.value == (hour.value >= 12));
            return hour.set(hour12.value % 12 +
                            (afternoon.there && afternoon.value ? 12 : 0));
        }
        return !afternoon.there || !hour.there ||
               afternoon.value == (hour.value >= 12);
    }
    bool result(__time_read &to)
    {
        switch (kind_) {
        case __time_kind::__day:
            to.__day = static_cast<unsigned char>(day.value);
            return day.there;
        case __time_kind::__month:
            to.__month = static_cast<unsigned char>(month.value);
            return month.there;
        case __time_kind::__weekday:
            to.__weekday = static_cast<unsigned char>(weekday.value);
            return weekday.there;
        case __time_kind::__month_day:
            to.__month = static_cast<unsigned char>(month.value);
            to.__day = static_cast<unsigned char>(day.value);
            return month.there && day.there &&
                   (chrono::month(to.__month) / chrono::day(to.__day)).ok();
        case __time_kind::__year:
        case __time_kind::__year_month: {
            const bool good = find_year();
            to.__year = year.value;
            to.__month = static_cast<unsigned char>(month.value);
            return good && (kind_ == __time_kind::__year || month.there);
        }
        case __time_kind::__year_month_day: {
            const bool good = find_date();
            to.__year = year.value;
            to.__month = static_cast<unsigned char>(month.value);
            to.__day = static_cast<unsigned char>(day.value);
            return good;
        }
        default:
            break;
        }
        if (!find_hour())
            return false;
        long n = hour.value * 3600L + minute.value * 60L + second.value;
        to.__fraction = fraction;
        const bool leap = second.value == 60;
        if (kind_ == __time_kind::__duration) {
            to.__seconds = n + of_year.value * 86400L;
            return !leap && (timed || of_year.there);
        }
        if (!find_date() || (leap && kind_ != __time_kind::__utc_time))
            return false;
        n += __days_of(year.value, static_cast<unsigned>(month.value),
                       static_cast<unsigned>(day.value)) *
             86400L;
        if (kind_ != __time_kind::__local_time)
            n -= offset.value * 60L;
        switch (kind_) {
        case __time_kind::__utc_time:
            n -= leap;
            n += __leaps_before(sys_seconds(chrono::seconds(n))).count() + leap;
            if (leap &&
                !__leap_info(utc_seconds(chrono::seconds(n))).is_leap_second)
                return false;
            break;
        case __time_kind::__tai_time:
            n += 4383 * 86400L;
            break;
        case __time_kind::__gps_time:
            n -= 3657 * 86400L;
            break;
        default:
            break;
        }
        to.__seconds = n;
        return true;
    }
};
} // namespace

template <class Ch>
bool __read_time_value(basic_istream<Ch> &in, const Ch *format, __time_kind k,
                       unsigned digits, __time_read &to,
                       basic_string<Ch> *abbreviation, minutes *offset)
{
    const typename basic_istream<Ch>::sentry ready(in, true);
    if (!ready)
        return false;
    ios_base::iostate state = ios_base::goodbit;
    bool good = false;
    try {
        Reader<Ch> r(in, k, digits);
        good = r.all(format) && r.result(to);
        if (!good)
            state |= ios_base::failbit;
        if (r.end)
            state |= ios_base::eofbit;
        if (good && abbreviation)
            *abbreviation = static_cast<basic_string<Ch> &&>(r.zone);
        if (good && offset && r.offset.there)
            *offset = minutes(r.offset.value);
    } catch (...) {
        in.__failed(); // [istream.unformatted]/1
        return false;
    }
    in.setstate(state);
    return good;
}
template bool __read_time_value(istream &, const char *, __time_kind, unsigned,
                                __time_read &, string *, minutes *);
template bool __read_time_value(wistream &, const wchar_t *, __time_kind,
                                unsigned, __time_read &, wstring *, minutes *);

} // namespace chrono
} // namespace __v1
} // namespace std

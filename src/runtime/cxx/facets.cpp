// The work of the facets in <__v/facets.h>, on a stream buffer.
#include <iomanip>
#include <istream>
#include <locale>
#include <locale.h>
#include <mutex>
#include <nl_types.h>
#include <ostream>
#include <stdio.h>
#include <stdlib.h>
#include <vector>
#include <wchar.h>

namespace std
{
inline namespace __v1
{

// ---- numbers: the streams' way ----

template <class Ch, class T>
void __read_number(basic_streambuf<Ch> &b, ios_base &io, __iostate &state, T &v)
{
    basic_istream<Ch> i(&b);
    i.flags((io.flags() & ~ios_base::skipws) | __fmt_direct);
    i.ios_base::imbue(io.getloc());
    i >> v;
    state = i.rdstate();
}
template <class Ch, class T>
void __write_number(basic_streambuf<Ch> &b, ios_base &io, Ch fill, T v)
{
    basic_ostream<Ch> o(&b);
    o.flags((io.flags() & ~ios_base::unitbuf) | __fmt_direct);
    o.ios_base::imbue(io.getloc());
    o.precision(io.precision());
    o.width(io.width(0));
    o.fill(fill);
    o << v;
}
#define READ(T)                                                                \
    template void __read_number(streambuf &, ios_base &, __iostate &, T &);    \
    template void __read_number(wstreambuf &, ios_base &, __iostate &, T &);
READ(bool)
READ(long)
READ(long long)
READ(unsigned short)
READ(unsigned)
READ(unsigned long)
READ(unsigned long long)
READ(float)
READ(double)
READ(long double)
READ(void *)
#define WRITE(T)                                                               \
    template void __write_number(streambuf &, ios_base &, char, T);            \
    template void __write_number(wstreambuf &, ios_base &, wchar_t, T);
WRITE(bool)
WRITE(long)
WRITE(long long)
WRITE(unsigned long)
WRITE(unsigned long long)
WRITE(double)
WRITE(long double)
WRITE(const void *)

namespace
{
// reads one character after the other
template <class Ch> struct Reader {
    using Tr = char_traits<Ch>;
    basic_streambuf<Ch> &b;
    bool end = false;
    Ch c = Ch();

    explicit Reader(basic_streambuf<Ch> &x) : b(x)
    {
        look();
    }
    void look()
    {
        const typename Tr::int_type i = b.sgetc();
        end = Tr::eq_int_type(i, Tr::eof());
        c = end ? Ch() : Tr::to_char_type(i);
    }
    void next()
    {
        b.sbumpc();
        look();
    }
    bool takes(Ch x)
    {
        if (end || c != x)
            return false;
        next();
        return true;
    }
    bool is_digit() const
    {
        return !end && c >= Ch('0') && c <= Ch('9');
    }
    bool is_space() const
    {
        return !end && (c == Ch(' ') || (c >= Ch('\t') && c <= Ch('\r')));
    }
    void spaces()
    {
        while (is_space())
            next();
    }
};

// ---- times ----

constexpr const char *weekdays[] = {"sunday",    "monday",   "tuesday",
                                    "wednesday", "thursday", "friday",
                                    "saturday"};
constexpr const char *months[] = {
    "january", "february", "march",     "april",   "may",      "june",
    "july",    "august",   "september", "october", "november", "december"};

template <class Ch> struct TimeReader {
    Reader<Ch> r;
    tm *t;
    int century = -1;
    bool is_afternoon = false, is_twelve = false;

    TimeReader(basic_streambuf<Ch> &b, tm *x) : r(b), t(x)
    {
    }
    // a number of at most `digits` digits
    bool number(int &to, int digits, int least, int most, int less = 0)
    {
        r.spaces();
        if (!r.is_digit())
            return false;
        int v = 0;
        for (; digits && r.is_digit(); --digits, r.next())
            v = v * 10 + static_cast<int>(r.c - Ch('0'));
        if (v < least || v > most)
            return false;
        to = v - less;
        return true;
    }
    // one of the names, whole or its first three letters
    bool name(int &to, const char *const *names, int n)
    {
        r.spaces();
        unsigned may = (1u << n) - 1;
        for (size_t k = 0;; ++k) {
            unsigned on = 0;
            const Ch c = r.end                              ? Ch()
                         : r.c >= Ch('A') && r.c <= Ch('Z') ? Ch(r.c + 32)
                                                            : r.c;
            for (int i = 0; c && i != n; ++i)
                if (may >> i & 1 && Ch(names[i][k]) == c)
                    on |= 1u << i;
            if (on) {
                may = on;
                r.next();
                continue;
            }
            for (int i = 0; i != n; ++i)
                if (may >> i & 1 && (k == 3 || (k > 3 && !names[i][k]))) {
                    to = i;
                    return true;
                }
            return false;
        }
    }
    bool all(const char *format)
    {
        for (; *format; ++format)
            if (*format == '%' ? !one(*++format) : !literal(Ch(*format)))
                return false;
        return true;
    }
    bool literal(Ch c)
    {
        if (c == Ch(' ') || (c >= Ch('\t') && c <= Ch('\r'))) {
            r.spaces();
            return true;
        }
        return r.takes(c);
    }
    bool one(char c)
    {
        int v;
        switch (c) {
        case 'a':
        case 'A':
            return name(t->tm_wday, weekdays, 7);
        case 'b':
        case 'B':
        case 'h':
            return name(t->tm_mon, months, 12);
        case 'c':
            return all("%a %b %e %H:%M:%S %Y");
        case 'C':
            return number(century, 2, 0, 99);
        case 'd':
        case 'e':
            return number(t->tm_mday, 2, 1, 31);
        case 'D':
        case 'x':
            return all("%m/%d/%y");
        case 'F':
            return all("%Y-%m-%d");
        case 'H':
            return number(t->tm_hour, 2, 0, 23);
        case 'I':
            if (!number(v, 2, 1, 12))
                return false;
            is_twelve = true;
            t->tm_hour = v % 12;
            return true;
        case 'j':
            return number(t->tm_yday, 3, 1, 366, 1);
        case 'm':
            return number(t->tm_mon, 2, 1, 12, 1);
        case 'M':
            return number(t->tm_min, 2, 0, 59);
        case 'n':
        case 't':
            r.spaces();
            return true;
        case 'p': {
            r.spaces();
            const bool pm = r.c == Ch('p') || r.c == Ch('P');
            if (!pm && r.c != Ch('a') && r.c != Ch('A'))
                return false;
            r.next();
            if (r.c != Ch('m') && r.c != Ch('M'))
                return false;
            r.next();
            is_afternoon = pm;
            if (!is_twelve)
                t->tm_hour = t->tm_hour % 12 + (pm ? 12 : 0);
            return true;
        }
        case 'r':
            return all("%I:%M:%S %p");
        case 'R':
            return all("%H:%M");
        case 'S':
            return number(t->tm_sec, 2, 0, 60);
        case 'T':
        case 'X':
            return all("%H:%M:%S");
        case 'u':
            if (!number(v, 1, 1, 7))
                return false;
            t->tm_wday = v % 7;
            return true;
        case 'U':
        case 'V':
        case 'W':
            return number(v, 2, 0, 53);
        case 'w':
            return number(t->tm_wday, 1, 0, 6);
        case 'y':
            if (!number(v, 2, 0, 99))
                return false;
            t->tm_year = v < 69 ? v + 100 : v;
            return true;
        case 'Y':
            return number(t->tm_year, 4, 0, 9999, 1900);
        case 'z': {
            r.spaces();
            const bool minus = r.c == Ch('-');
            if (!r.takes(Ch('+')) && !r.takes(Ch('-')))
                return false;
            int m;
            if (!number(v, 2, 0, 23))
                return false;
            r.takes(Ch(':'));
            if (!number(m, 2, 0, 59))
                return false;
            t->tm_gmtoff = (minus ? -60L : 60L) * (v * 60 + m);
            return true;
        }
        case '%':
            return r.takes(Ch('%'));
        default:
            return false;
        }
    }
    void finish()
    {
        if (is_twelve && is_afternoon)
            t->tm_hour += 12;
        if (century >= 0)
            t->tm_year = century * 100 - 1900 + (t->tm_year % 100);
    }
};
} // namespace
template <class Ch>
void __read_time(basic_streambuf<Ch> &b, const locale &, __iostate &state,
                 tm *t, const Ch *f, const Ch *end)
{
    TimeReader<Ch> r(b, t);
    bool good = true;
    for (; good && f != end; ++f) {
        if (*f != Ch('%') || end - f < 2) {
            good = r.literal(*f);
            continue;
        }
        ++f;
        if ((*f == Ch('E') || *f == Ch('O')) && end - f > 1)
            ++f;
        good = r.one(static_cast<char>(*f));
    }
    if (good)
        r.finish();
    else
        state |= ios_base::failbit;
    if (r.r.end)
        state |= ios_base::eofbit;
}
template void __read_time(streambuf &, const locale &, __iostate &, tm *,
                          const char *, const char *);
template void __read_time(wstreambuf &, const locale &, __iostate &, tm *,
                          const wchar_t *, const wchar_t *);

// with the names of the system's locale l; null: those of "C"
template <class Ch>
void __write_time(basic_streambuf<Ch> &b, const tm *t, char conversion,
                  char modifier, void *l)
{
    static const locale_t c = newlocale(LC_ALL_MASK, "C", nullptr);
    const locale_t here = l ? static_cast<locale_t>(l) : c;
    Ch format[5], text[256], *f = format;
    *f++ = Ch('%');
    if (modifier)
        *f++ = static_cast<Ch>(modifier);
    *f++ = static_cast<Ch>(conversion);
    *f = 0;
    size_t n;
    if constexpr (sizeof(Ch) == 1)
        n = strftime_l(text, sizeof text, format, t, here);
    else
        n = wcsftime_l(text, sizeof text / sizeof(Ch), format, t, here);
    b.sputn(text, static_cast<streamsize>(n));
}
template void __write_time(streambuf &, const tm *, char, char, void *);
template void __write_time(wstreambuf &, const tm *, char, char, void *);

// ---- money ----

string __money_digits(long double v)
{
    char text[64];
    const int n = snprintf(text, sizeof text, "%.0Lf", v);
    if (n < static_cast<int>(sizeof text))
        return string(text, static_cast<size_t>(n));
    string large(static_cast<size_t>(n), '0');
    snprintf(large.data(), large.size() + 1, "%.0Lf", v);
    return large;
}
long double __money_amount(const string &s)
{
    return strtold(s.c_str(), nullptr);
}

namespace
{
template <class Ch> struct Money {
    basic_string<Ch> symbol, positive, negative;
    string grouping;
    Ch point, comma;
    size_t fraction;
    money_base::pattern for_positive, for_negative;

    template <bool intl> void take(const moneypunct<Ch, intl> &p)
    {
        symbol = p.curr_symbol();
        positive = p.positive_sign();
        negative = p.negative_sign();
        grouping = p.grouping();
        point = p.decimal_point();
        comma = p.thousands_sep();
        const int n = p.frac_digits();
        fraction = n > 0 ? static_cast<size_t>(n) : 0;
        for_positive = p.pos_format();
        for_negative = p.neg_format();
    }
    Money(const locale &l, bool intl)
    {
        if (intl)
            take(use_facet<moneypunct<Ch, true>>(l));
        else
            take(use_facet<moneypunct<Ch, false>>(l));
    }
};
} // namespace

// [locale.money.put.virtuals]
template <class Ch>
void __write_money(basic_streambuf<Ch> &b, bool intl, ios_base &io, Ch fill,
                   const string &digits)
{
    const Money<Ch> m(io.getloc(), intl);
    const bool minus = !digits.empty() && digits[0] == '-';
    const size_t from = minus;
    size_t n = from;
    while (n < digits.size() && digits[n] >= '0' && digits[n] <= '9')
        ++n;
    string units = digits.substr(from, n - from);
    if (units.size() <= m.fraction)
        units.insert(0, m.fraction + 1 - units.size(), '0');
    const size_t whole = units.size() - m.fraction;
    basic_string<Ch> value;
    for (size_t i = 0; i != whole; ++i)
        value += static_cast<Ch>(units[i]);
    size_t at = whole;
    for (size_t g = 0; !m.grouping.empty();) {
        const int k = static_cast<signed char>(m.grouping[g]);
        if (k <= 0 || k == 127 || at <= static_cast<size_t>(k))
            break;
        at -= static_cast<size_t>(k);
        value.insert(at, 1, m.comma);
        if (g + 1 < m.grouping.size())
            ++g;
    }
    if (m.fraction) {
        value += m.point;
        for (size_t i = whole; i != units.size(); ++i)
            value += static_cast<Ch>(units[i]);
    }

    const basic_string<Ch> &sign = minus ? m.negative : m.positive;
    basic_string<Ch> text;
    size_t inside = 0;
    for (const char part : (minus ? m.for_negative : m.for_positive).field) {
        switch (part) {
        case money_base::symbol:
            if (io.flags() & ios_base::showbase)
                text += m.symbol;
            break;
        case money_base::sign:
            if (!sign.empty())
                text += sign[0];
            break;
        case money_base::value:
            text += value;
            break;
        case money_base::space:
            inside = text.size();
            text += Ch(' ');
            break;
        default:
            inside = text.size();
            break;
        }
    }
    if (sign.size() > 1)
        text.append(sign, 1);
    const streamsize width = io.width(0);
    if (width > static_cast<streamsize>(text.size())) {
        const size_t more = static_cast<size_t>(width) - text.size();
        const __fmtflags adjust = io.flags() & ios_base::adjustfield;
        text.insert(adjust == __fmt_left       ? text.size()
                    : adjust == __fmt_internal ? inside
                                               : 0,
                    more, fill);
    }
    for (const Ch c : text)
        b.sputc(c);
}
template void __write_money(streambuf &, bool, ios_base &, char,
                            const string &);
template void __write_money(wstreambuf &, bool, ios_base &, wchar_t,
                            const string &);

// [locale.money.get.virtuals]
template <class Ch>
static bool read_money(Reader<Ch> &r, const Money<Ch> &m, ios_base &io,
                       string &digits)
{
    bool minus = false;
    const basic_string<Ch> *sign = nullptr;
    const auto &field = m.for_negative.field;
    for (int i = 0; i != 4; ++i) {
        switch (field[i]) {
        case money_base::space:
            if (!r.is_space())
                return false;
            r.spaces();
            break;
        case money_base::none:
            if (i != 3)
                r.spaces();
            break;
        case money_base::symbol: {
            // (it has to be there with showbase only, and is no part of what ends the amount)
            const bool needed = io.flags() & ios_base::showbase;
            size_t k = 0;
            while (k != m.symbol.size() && r.takes(m.symbol[k]))
                ++k;
            if (k != m.symbol.size() && (k || needed))
                return false;
            break;
        }
        case money_base::sign:
            if (!m.positive.empty() && r.takes(m.positive[0])) {
                sign = &m.positive;
            } else if (!m.negative.empty() && r.takes(m.negative[0])) {
                sign = &m.negative;
                minus = true;
            } else if (!m.positive.empty() && !m.negative.empty()) {
                return false;
            } else {
                // (of the two, the one that is empty)
                minus = m.negative.empty() && !m.positive.empty();
            }
            break;
        default: {
            size_t after = 0;
            bool in_fraction = false;
            for (;;) {
                if (r.is_digit()) {
                    if (in_fraction && after++ == m.fraction)
                        break;
                    digits += static_cast<char>(r.c);
                    r.next();
                } else if (!in_fraction && m.fraction && r.takes(m.point)) {
                    in_fraction = true;
                } else if (in_fraction || m.grouping.empty() ||
                           !r.takes(m.comma)) {
                    break;
                }
            }
            if (digits.empty() || (in_fraction && after < m.fraction))
                return false;
            break;
        }
        }
    }
    for (size_t k = 1; sign && k < sign->size(); ++k)
        if (!r.takes((*sign)[k]))
            return false;
    const size_t zeros = digits.find_first_not_of('0');
    digits.erase(0, zeros == string::npos ? digits.size() - 1 : zeros);
    if (minus)
        digits.insert(0, 1, '-');
    return true;
}
template <class Ch>
void __read_money(basic_streambuf<Ch> &b, bool intl, ios_base &io,
                  __iostate &state, string &digits)
{
    const Money<Ch> m(io.getloc(), intl);
    Reader<Ch> r(b);
    if (!read_money(r, m, io, digits))
        state |= ios_base::failbit;
    if (r.end)
        state |= ios_base::eofbit;
}
template void __read_money(streambuf &, bool, ios_base &, __iostate &,
                           string &);
template void __read_money(wstreambuf &, bool, ios_base &, __iostate &,
                           string &);

template <class Ch, class T>
static void put_money_to(basic_ostream<Ch> &o, const T &v, bool intl)
{
    const typename basic_ostream<Ch>::sentry ok(o);
    if (!ok)
        return;
    bool failed = false;
    try {
        const locale l = o.getloc();
        failed = use_facet<money_put<Ch>>(l)
                     .put(ostreambuf_iterator<Ch>(o), intl, o, o.fill(), v)
                     .failed();
    } catch (...) {
        o.__failed();
    }
    if (failed)
        o.setstate(ios_base::badbit);
}
template <class Ch, class T>
static void get_money_from(basic_istream<Ch> &i, T &v, bool intl)
{
    const typename basic_istream<Ch>::sentry ok(i);
    if (!ok)
        return;
    __iostate state = ios_base::goodbit;
    try {
        const locale l = i.getloc();
        use_facet<money_get<Ch>>(l).get(istreambuf_iterator<Ch>(i),
                                        istreambuf_iterator<Ch>(), intl, i,
                                        state, v);
    } catch (...) {
        i.__failed();
    }
    if (state)
        i.setstate(state);
}
#define MONEY(Ch)                                                              \
    template <>                                                                \
    void __put_money(basic_ostream<Ch> &o, long double v, bool intl)           \
    {                                                                          \
        put_money_to(o, v, intl);                                              \
    }                                                                          \
    template <>                                                                \
    void __put_money(basic_ostream<Ch> &o, const basic_string<Ch> &v,          \
                     bool intl)                                                \
    {                                                                          \
        put_money_to(o, v, intl);                                              \
    }                                                                          \
    template <>                                                                \
    void __get_money(basic_istream<Ch> &i, long double &v, bool intl)          \
    {                                                                          \
        get_money_from(i, v, intl);                                            \
    }                                                                          \
    template <>                                                                \
    void __get_money(basic_istream<Ch> &i, basic_string<Ch> &v, bool intl)     \
    {                                                                          \
        get_money_from(i, v, intl);                                            \
    }
MONEY(char)
MONEY(wchar_t)

// ---- messages ----

static mutex catalogs_lock;
static vector<nl_catd> &catalogs()
{
    static vector<nl_catd> *const all = new vector<nl_catd>;
    return *all;
}
static const nl_catd closed = reinterpret_cast<nl_catd>(-1);
int __open_messages(const string &name)
{
    const nl_catd c = catopen(name.c_str(), NL_CAT_LOCALE);
    if (c == closed)
        return -1;
    const lock_guard<mutex> l(catalogs_lock);
    catalogs().push_back(c);
    return static_cast<int>(catalogs().size()) - 1;
}
string __get_message(int which, int set, int id, const char *other)
{
    const lock_guard<mutex> l(catalogs_lock);
    if (which < 0 || static_cast<size_t>(which) >= catalogs().size() ||
        catalogs()[static_cast<size_t>(which)] == closed)
        return other;
    return catgets(catalogs()[static_cast<size_t>(which)], set, id, other);
}
void __close_messages(int which)
{
    const lock_guard<mutex> l(catalogs_lock);
    if (which < 0 || static_cast<size_t>(which) >= catalogs().size())
        return;
    nl_catd &c = catalogs()[static_cast<size_t>(which)];
    if (c != closed)
        catclose(c);
    c = closed;
}

} // namespace __v1
} // namespace std

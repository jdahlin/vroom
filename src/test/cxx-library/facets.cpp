// The facets of numbers, times, money and messages [locale.categories]
#include <assert.h>
#include <iomanip>
#include <iterator>
#include <locale>
#include <sstream>
#include <string.h>
#include <string>

using std::ios_base;
using std::locale;

// numbers in brackets
struct Brackets : std::num_put<char> {
    iter_type do_put(iter_type o, ios_base &i, char fill,
                     long v) const override
    {
        *o++ = '[';
        o = std::num_put<char>::do_put(o, i, fill, v);
        *o++ = ']';
        return o;
    }
};
struct Doubles : std::num_get<char> {
    iter_type do_get(iter_type b, iter_type e, ios_base &i,
                     ios_base::iostate &s, long &v) const override
    {
        b = std::num_get<char>::do_get(b, e, i, s, v);
        v *= 2;
        return b;
    }
};
struct Day : std::time_put<char> {
    iter_type do_put(iter_type o, ios_base &i, char fill, const tm *t, char f,
                     char m) const override
    {
        *o++ = '<';
        o = std::time_put<char>::do_put(o, i, fill, t, f, m);
        *o++ = '>';
        return o;
    }
};
struct Crowns : std::moneypunct<char> {
    std::string do_curr_symbol() const override
    {
        return "kr";
    }
    int do_frac_digits() const override
    {
        return 2;
    }
    std::string do_grouping() const override
    {
        return "\3";
    }
    char do_thousands_sep() const override
    {
        return ' ';
    }
    pattern do_pos_format() const override
    {
        return {{sign, value, space, symbol}};
    }
    pattern do_neg_format() const override
    {
        return {{sign, value, space, symbol}};
    }
};
// one of a program's own, with an id of its own
struct Own : locale::facet {
    static locale::id id;
    int v = 7;
};
locale::id Own::id;

static void numbers()
{
    std::ostringstream o;
    std::string s;
    const auto &put =
        std::use_facet<std::num_put<char, std::back_insert_iterator<std::string>>>(
            locale());
    o << std::hex << std::showbase << std::setw(8) << std::left;
    put.put(std::back_inserter(s), o, '.', 255L);
    assert(s == "0xff...." && o.width() == 0);
    s.clear();
    o << std::setprecision(3);
    put.put(std::back_inserter(s), o, ' ', 2.0 / 3);
    assert(s == "0.667");

    const char text[] = "42x";
    const auto &get = std::use_facet<std::num_get<char, const char *>>(locale());
    ios_base::iostate e = ios_base::goodbit;
    std::istringstream i;
    long v = 0;
    assert(get.get(text, text + 3, i, e, v) == text + 2 && v == 42 &&
           e == ios_base::goodbit);
    double d = 0;
    assert(get.get(text, text + 2, i, e, d) == text + 2 && d == 42 &&
           e == ios_base::eofbit);
    assert(get.get(text + 2, text + 3, i, e, v) == text + 2 &&
           e == ios_base::failbit);

    // the streams use the one that is in their locale
    std::ostringstream p;
    const locale in(locale(), new Brackets);
    p.imbue(in);
    p << 5 << ' ' << 6L << ' ' << 7u << ' ' << 1.5;
    assert(p.str() == "[5] [6] 7 1.5");
    std::istringstream q("21 4");
    q.imbue(locale(in, new Doubles));
    int a, b;
    q >> a >> b;
    assert(a == 42 && b == 8 && q.eof());
    // ... and not when the category is another locale's
    p.str("");
    p.imbue(locale(in, locale::classic(), locale::numeric));
    p << 5;
    assert(p.str() == "5");
    p.str("");
    p.imbue(locale::classic().combine<std::num_put<char>>(in));
    p << 5;
    assert(p.str() == "[5]");
}

static void times()
{
    tm t{};
    std::istringstream i("2026-12-31 23:59:58 rest");
    i >> std::get_time(&t, "%Y-%m-%d %H:%M:%S");
    assert(i && t.tm_year == 126 && t.tm_mon == 11 && t.tm_mday == 31 &&
           t.tm_hour == 23 && t.tm_min == 59 && t.tm_sec == 58);
    std::string rest;
    i >> rest;
    assert(rest == "rest");
    std::istringstream j("Thu, September 3 05:06 pm");
    j >> std::get_time(&t, "%a, %b %d %I:%M %p");
    assert(j && t.tm_wday == 4 && t.tm_mon == 8 && t.tm_mday == 3 &&
           t.tm_hour == 17 && t.tm_min == 6);
    std::istringstream k("2026-13-01");
    k >> std::get_time(&t, "%Y-%m-%d");
    assert(k.fail());

    std::ostringstream o;
    o << std::put_time(&t, "%H:%M");
    assert(o.str() == "17:06");
    o.str("");
    o.imbue(locale(locale(), new Day));
    o << std::put_time(&t, "%H:%M!");
    assert(o.str() == "<17>:<06>!");
    std::string s;
    const char f[] = "at %H";
    std::use_facet<std::time_put<char, std::back_insert_iterator<std::string>>>(
        locale())
        .put(std::back_inserter(s), o, ' ', &t, f, f + 5);
    assert(s == "at 17");

    const char text[] = "Monday";
    const auto &get = std::use_facet<std::time_get<char, const char *>>(locale());
    ios_base::iostate e = ios_base::goodbit;
    assert(get.get_weekday(text, text + 6, o, e, &t) == text + 6 &&
           t.tm_wday == 1);
    assert(get.date_order() == std::time_base::mdy);
}

static void money()
{
    const locale l(locale(), new Crowns);
    std::ostringstream o;
    o.imbue(l);
    o << std::showbase << std::put_money(-123456789.0L) << ' '
      << std::put_money("5");
    assert(o.str() == "-1 234 567.89 kr 0.05 kr");
    std::istringstream i("-1 234 567.89 kr");
    i.imbue(l);
    long double v = 0;
    i >> std::get_money(v);
    assert(!i.fail() && v == -123456789.0L);
    std::string digits;
    std::istringstream j("12.50 kr");
    j.imbue(l);
    j >> std::get_money(digits);
    assert(digits == "1250");
}

int main()
{
    numbers();
    times();
    money();

    const auto &m = std::use_facet<std::messages<char>>(locale());
    assert(m.open("there-is-no-such-catalog", locale()) < 0);

    assert(!std::has_facet<Own>(locale()) &&
           std::has_facet<std::num_put<char>>(locale()) &&
           !std::has_facet<Brackets>(locale()));
    assert(std::use_facet<Own>(locale(locale(), new Own)).v == 7);
    try {
        std::use_facet<Own>(locale());
        assert(false);
    } catch (const std::bad_cast &) {
    }
    const locale w(locale(), new std::numpunct_byname<char>("C"));
    assert(std::use_facet<std::numpunct<char>>(w).decimal_point() == '.');
}

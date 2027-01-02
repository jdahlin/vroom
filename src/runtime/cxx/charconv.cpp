// <charconv>: numbers to text and back [charconv.to.chars], [charconv.from.chars].
#include <charconv>
#include <limits>
#include <locale.h>
#include <stdio.h>
#include <stdlib.h>
#include <string>

namespace std
{
inline namespace __v1
{

static constexpr char digits[] = "0123456789abcdefghijklmnopqrstuvwxyz";

// two digits at once
static constexpr auto pairs = [] {
    struct {
        char text[200];
    } t{};
    for (int i = 0; i != 100; ++i) {
        t.text[2 * i] = static_cast<char>('0' + i / 10);
        t.text[2 * i + 1] = static_cast<char>('0' + i % 10);
    }
    return t;
}();

static to_chars_result written(char *first, char *last, const char *text,
                               size_t n) noexcept
{
    if (static_cast<size_t>(last - first) < n)
        return {last, errc::value_too_large};
    __builtin_memcpy(first, text, n);
    return {first + n, errc()};
}
template <class Word>
static to_chars_result put(char *first, char *last, Word v, bool negative,
                           int base) noexcept
{
    char text[130];
    char *const end = text + sizeof text;
    char *p = end;
    const auto b = static_cast<unsigned>(base);
    if (base == 10) {
        for (; v >= 100; v /= 100)
            __builtin_memcpy(p -= 2, pairs.text + 2 * (v % 100), 2);
        if (v >= 10)
            __builtin_memcpy(p -= 2, pairs.text + 2 * v, 2);
        else
            *--p = static_cast<char>('0' + static_cast<int>(v));
    } else if (!(b & (b - 1))) {
        const int shift = __builtin_ctz(b);
        do
            *--p = digits[static_cast<unsigned>(v) & (b - 1)];
        while (v >>= shift);
    } else {
        do
            *--p = digits[v % b];
        while (v /= b);
    }
    if (negative)
        *--p = '-';
    return written(first, last, p, static_cast<size_t>(end - p));
}
to_chars_result __to_chars(char *first, char *last, unsigned long long v,
                           bool negative, int base) noexcept
{
    return put(first, last, v, negative, base);
}
to_chars_result __to_chars(char *first, char *last, unsigned __int128 v,
                           bool negative, int base) noexcept
{
    if (v <= ~0ull)
        return put(first, last, static_cast<unsigned long long>(v), negative,
                   base);
    return put(first, last, v, negative, base);
}

static int digit_of(char c)
{
    if (c >= '0' && c <= '9')
        return c - '0';
    c = static_cast<char>(c | ' ');
    return c >= 'a' && c <= 'z' ? c - 'a' + 10 : 99;
}
template <class Word>
static from_chars_result get(const char *first, const char *last, Word &v,
                             Word most, Word less, int base) noexcept
{
    const char *p = first;
    const bool negative = less && p != last && *p == '-';
    if (negative) {
        ++p;
        most = less;
    }
    const char *const from = p;
    const Word before = most / static_cast<unsigned>(base);
    const auto left = static_cast<int>(most % static_cast<unsigned>(base));
    Word u = 0;
    bool fits = true;
    for (int d; p != last && (d = digit_of(*p)) < base; ++p) {
        if (u > before || (u == before && d > left))
            fits = false;
        u = u * static_cast<unsigned>(base) + static_cast<unsigned>(d);
    }
    if (p == from)
        return {first, errc::invalid_argument};
    if (!fits)
        return {p, errc::result_out_of_range};
    v = negative ? -u : u;
    return {p, errc()};
}
from_chars_result __from_chars(const char *first, const char *last,
                               unsigned long long &v, unsigned long long most,
                               unsigned long long less, int base) noexcept
{
    return get(first, last, v, most, less, base);
}
from_chars_result __from_chars(const char *first, const char *last,
                               unsigned __int128 &v, unsigned __int128 most,
                               unsigned __int128 less, int base) noexcept
{
    return get(first, last, v, most, less, base);
}

// ---- floating point: libc's conversions, which are exact, in the C locale ----

namespace
{
locale_t c_locale()
{
    static const locale_t c = newlocale(LC_ALL_MASK, "C", nullptr);
    return c;
}
class InC
{
    locale_t old = uselocale(c_locale());

  public:
    ~InC()
    {
        uselocale(old);
    }
};
} // namespace
static float parsed(const char *s, char **end, float)
{
    return strtof_l(s, end, c_locale());
}
static double parsed(const char *s, char **end, double)
{
    return strtod_l(s, end, c_locale());
}
static long double parsed(const char *s, char **end, long double)
{
    return strtold_l(s, end, c_locale());
}
// %La begins with any digit that is not 0, which depends on the format of the type.  This begins with 1, as a double does.
static to_chars_result print_hex(char *first, char *last, long double v,
                                 int precision)
{
    string text;
    if (__builtin_signbit(v)) {
        text += '-';
        v = -v;
    }
    int exponent = 0;
    char of[32]; // the digits, and zeros
    __builtin_memset(of, 0, sizeof of);
    int n = 0;
    if (v != 0) {
        v = __builtin_frexpl(v, &exponent) * 2;
        --exponent;
        do {
            of[n] = static_cast<char>(v);
            v = (v - of[n++]) * 16;
        } while (v != 0);
    }
    if (precision >= 0 && n > precision + 1) {
        const int half = of[precision + 1];
        bool more = false;
        for (int i = precision + 2; i < n; ++i)
            more |= of[i] != 0;
        n = precision + 1;
        int i = n - 1;
        if (half > 8 || (half == 8 && (more || of[i] % 2)))
            while (++of[i] == 16)
                of[i--] = 0;
    }
    text += digits[static_cast<int>(of[0])];
    const int after = precision >= 0 ? precision : n > 1 ? n - 1 : 0;
    if (after)
        text += '.';
    for (int i = 1; i <= after; ++i)
        text += i < n ? digits[static_cast<int>(of[i])] : '0';
    char end[16];
    text.append(
        end, static_cast<size_t>(snprintf(end, sizeof end, "p%+d", exponent)));
    return written(first, last, text.data(), text.size());
}

// printf's `conversion`, with this precision if it has one
template <class T>
static to_chars_result print(char *first, char *last, T v, char conversion,
                             int precision)
{
    if (conversion == 'a' && sizeof(T) > sizeof(double) && v - v == 0)
        return print_hex(first, last, static_cast<long double>(v), precision);
    const InC locale;
    char format[8], *q = format;
    *q++ = '%';
    if (precision >= 0) {
        *q++ = '.';
        *q++ = '*';
    }
    if (sizeof(T) > sizeof(double))
        *q++ = 'L';
    *q++ = conversion;
    *q = 0;
    const auto into = [&](char *to, size_t size) {
        if (precision >= 0)
            return snprintf(to, size, format, precision, v);
        return snprintf(to, size, format, v);
    };
    char small[200];
    string large;
    char *text = small;
    const int n = into(small, sizeof small);
    if (n >= static_cast<int>(sizeof small)) {
        large.resize(static_cast<size_t>(n));
        text = large.data();
        into(text, static_cast<size_t>(n) + 1);
    }
    auto size = static_cast<size_t>(n);
    // (no 0x)
    if (conversion == 'a' && v - v == 0) {
        const size_t at = *text == '-';
        __builtin_memmove(text + at, text + at + 2, size - at - 2);
        size -= 2;
    }
    return written(first, last, text, size);
}

namespace
{
// the fewest digits that give the number back, and of those the ones nearest to it
struct Shortest {
    char text[40];
    int count;
    int exponent; // of the first
};
} // namespace
template <class T> static Shortest shortest(T v)
{
    const InC locale;
    Shortest s;
    char text[64];
    const int most = numeric_limits<T>::max_digits10;
    // (a subnormal number has fewer)
    const int least =
        v < numeric_limits<T>::min() ? 1 : numeric_limits<T>::digits10;
    for (int n = least; n <= most; ++n) {
        if constexpr (sizeof(T) > sizeof(double))
            snprintf(text, sizeof text, "%.*Le", n - 1, v);
        else
            snprintf(text, sizeof text, "%.*e", n - 1, static_cast<double>(v));
        if (n == most || parsed(text, nullptr, T()) == v)
            break;
    }
    const char *p = text;
    s.count = 0;
    for (; *p != 'e'; ++p)
        if (*p != '.')
            s.text[s.count++] = *p;
    s.exponent = atoi(p + 1);
    while (s.count > 1 && s.text[s.count - 1] == '0')
        --s.count;
    return s;
}
template <class T>
static to_chars_result put_shortest(char *first, char *last, T v,
                                    int form) // (0: whichever is shorter)
{
    if (v - v != 0)
        return print(first, last, v, 'f', -1);
    if (form == static_cast<int>(chars_format::hex))
        return print(first, last, v, 'a', -1);
    char text[80];
    char *p = text;
    if (__builtin_signbit(v)) {
        *p++ = '-';
        v = -v;
    }
    const Shortest s = v == 0 ? Shortest{{'0'}, 1, 0} : shortest(v);
    const int e = s.exponent, size = e < 0 ? -e : e;
    const int scientific = s.count + (s.count > 1) + 2 +
                           (size >= 1000  ? 4
                            : size >= 100 ? 3
                                          : 2);
    const int fixed = e < 0              ? s.count - e + 1
                      : e + 1 >= s.count ? e + 1
                                         : s.count + 1;
    bool is_fixed = form == static_cast<int>(chars_format::fixed);
    if (form == static_cast<int>(chars_format::general))
        is_fixed = e >= -4 && e < 6; // (as %g chooses)
    else if (!form)
        is_fixed = fixed <= scientific;
    if (!is_fixed) {
        *p++ = s.text[0];
        if (s.count > 1)
            *p++ = '.';
        for (int i = 1; i < s.count; ++i)
            *p++ = s.text[i];
        *p++ = 'e';
        *p++ = e < 0 ? '-' : '+';
        char number[8];
        const int n = snprintf(number, sizeof number, "%02d", size);
        for (int i = 0; i != n; ++i)
            *p++ = number[i];
        return written(first, last, text, static_cast<size_t>(p - text));
    }
    if (e + 1 >= s.count) {
        // (an integer: all of its digits are as short as zeros, and nearer)
        if (p != text) {
            if (first == last)
                return {last, errc::value_too_large};
            *first++ = '-';
        }
        return print(first, last, v, 'f', 0);
    }
    string large;
    if (fixed > 60) {
        large.assign(static_cast<size_t>(fixed) + 2, '0');
        char *const start = large.data();
        char *q = start;
        if (p != text)
            *q++ = '-';
        q[1] = '.';
        __builtin_memcpy(q + 1 - e, s.text, static_cast<size_t>(s.count));
        return written(first, last, start,
                       static_cast<size_t>(q - start + fixed));
    }
    if (e < 0) {
        *p++ = '0';
        *p++ = '.';
        for (int i = -1; i != e; --i)
            *p++ = '0';
    }
    for (int i = 0; i != s.count; ++i) {
        *p++ = s.text[i];
        if (i == e)
            *p++ = '.';
    }
    return written(first, last, text, static_cast<size_t>(p - text));
}

template <class T>
static from_chars_result parse(const char *first, const char *last, T &v,
                               chars_format format)
{
    const from_chars_result none = {first, errc::invalid_argument};
    const char *p = first;
    if (p != last && *p == '-')
        ++p;
    const char *const number = p;
    const bool is_hex = format == chars_format::hex;
    const auto sees = [&](const char *at, const char *word) {
        for (; *word; ++word, ++at)
            if (at == last || (*at | ' ') != *word)
                return false;
        return true;
    };
    bool is_finite = true, is_zero = true;
    if (sees(p, "inf") || sees(p, "nan")) {
        is_finite = false;
        const bool is_nan = (*p | ' ') == 'n';
        p += sees(p, "infinity") ? 8 : 3;
        if (is_nan && p != last && *p == '(') {
            const char *q = p + 1;
            while (q != last && (digit_of(*q) != 99 || *q == '_'))
                ++q;
            if (q != last && *q == ')')
                p = q + 1;
        }
    } else {
        const int base = is_hex ? 16 : 10;
        bool any = false;
        for (bool point = false; p != last; ++p) {
            if (*p == '.' && !point) {
                point = true;
                continue;
            }
            const int d = digit_of(*p);
            if (d >= base)
                break;
            any = true;
            is_zero &= d == 0;
        }
        if (!any)
            return none;
        bool has_exponent = false;
        if (format != chars_format::fixed && p != last &&
            (*p | ' ') == (is_hex ? 'p' : 'e')) {
            const char *q = p + 1;
            if (q != last && (*q == '+' || *q == '-'))
                ++q;
            if (q != last && digit_of(*q) < 10) {
                while (q != last && digit_of(*q) < 10)
                    ++q;
                p = q;
                has_exponent = true;
            }
        }
        if (format == chars_format::scientific && !has_exponent)
            return none;
    }
    string text;
    if (number != first)
        text += '-';
    if (is_hex && is_finite)
        text += "0x";
    text.append(number, p);
    const T x = parsed(text.c_str(), nullptr, T());
    // (of a number that is no zero and not infinite)
    if (is_finite && !is_zero && (x == 0 || x - x != 0))
        return {p, errc::result_out_of_range};
    v = x;
    return {p, errc()};
}

#define FLOATING(T)                                                            \
    to_chars_result to_chars(char *first, char *last, T v)                     \
    {                                                                          \
        return put_shortest(first, last, v, 0);                                \
    }                                                                          \
    to_chars_result to_chars(char *first, char *last, T v, chars_format f)     \
    {                                                                          \
        return put_shortest(first, last, v, static_cast<int>(f));              \
    }                                                                          \
    to_chars_result to_chars(char *first, char *last, T v, chars_format f,     \
                             int precision)                                    \
    {                                                                          \
        const char conversion = f == chars_format::hex          ? 'a'          \
                                : f == chars_format::fixed      ? 'f'          \
                                : f == chars_format::scientific ? 'e'          \
                                                                : 'g';         \
        return print(first, last, v, conversion,                               \
                     precision < 0 ? 6 : precision);                           \
    }                                                                          \
    from_chars_result from_chars(const char *first, const char *last, T &v,    \
                                 chars_format f)                               \
    {                                                                          \
        return parse(first, last, v, f);                                       \
    }
FLOATING(float)
FLOATING(double)
FLOATING(long double)

} // namespace __v1
} // namespace std

// <format>: the fields of a format string, and the values of the standard's types [format.string.std].
#include <charconv>
#include <format>
#include <limits>
#include <locale>

#include "unicode-data.h"

namespace std
{
inline namespace __v1
{

format_error::~format_error() noexcept = default;
void __throw_format_error(const char *s)
{
#if __cpp_exceptions
    throw format_error(s);
#else
    __throw_runtime_error(s);
#endif
}

// ---- writing ----

template <class Ch> static void put(__format_sink<Ch> &s, const Ch *p, size_t n)
{
    while (n) {
        auto space = static_cast<size_t>(s.__e - s.__p);
        if (!space) {
            s.__full(&s);
            space = static_cast<size_t>(s.__e - s.__p);
        }
        const size_t some = n < space ? n : space;
        __builtin_memcpy(s.__p, p, some * sizeof(Ch));
        s.__p += some;
        p += some;
        n -= some;
    }
}
static void put(__format_sink<wchar_t> &s, const char *p, size_t n)
{
    for (; n; --n)
        s.__put(static_cast<wchar_t>(*p++));
}
template <class Ch>
static void put_fill(__format_sink<Ch> &s, char32_t c, size_t n)
{
    if constexpr (sizeof(Ch) == 1) {
        if (c >= 0x80) {
            char b[4];
            int size = 0;
            if (c < 0x800) {
                b[size++] = static_cast<char>(0xc0 | c >> 6);
            } else {
                if (c < 0x10000) {
                    b[size++] = static_cast<char>(0xe0 | c >> 12);
                } else {
                    b[size++] = static_cast<char>(0xf0 | c >> 18);
                    b[size++] = static_cast<char>(0x80 | (c >> 12 & 63));
                }
                b[size++] = static_cast<char>(0x80 | (c >> 6 & 63));
            }
            b[size++] = static_cast<char>(0x80 | (c & 63));
            for (; n; --n)
                put(s, b, static_cast<size_t>(size));
            return;
        }
    }
    for (; n; --n)
        s.__put(static_cast<Ch>(c));
}

// calls `write` for what has this many columns, in its field
template <class Ch, class Write>
static void put_field(__format_sink<Ch> &s, const __format_spec &f,
                      size_t columns, char align, Write write)
{
    const auto width = static_cast<size_t>(f.__width);
    if (columns >= width) {
        write();
        return;
    }
    const size_t pad = width - columns;
    if (f.__align)
        align = f.__align;
    const size_t before = align == '<' ? 0 : align == '>' ? pad : pad / 2;
    put_fill(s, f.__fill, before);
    write();
    put_fill(s, f.__fill, pad - before);
}

// ---- text, in columns ----

template <size_t n>
static unsigned find(const UnicodeRange (&table)[n], char32_t c)
{
    size_t low = 0;
    size_t high = n;
    while (low != high) {
        const size_t i = (low + high) / 2;
        if (c > table[i].last)
            low = i + 1;
        else if (c < table[i].first)
            high = i;
        else
            return table[i].kind;
    }
    return 0;
}
static unsigned grapheme_kind(char32_t c)
{
    if (c >= 0xac00 && c <= 0xd7a3)
        return (c - 0xac00) % 28 ? gcb_lvt : gcb_lv;
    return find(graphemes, c);
}
namespace
{
// whether there is a boundary of extended grapheme clusters before each character (UAX #29, GB3 to GB999)
struct Clusters {
    unsigned before = ~0u;   // the kind of the last one
    bool pictograph = false; // \p{Extended_Pictographic} Extend*
    bool joined = false;     // that and ZWJ
    bool odd_flag = false;   // an odd number of regional indicators
    int conjunct = 0;        // 1: a consonant, 2: and a linker after it

    bool starts(unsigned kind)
    {
        const unsigned b = kind & 15;
        const unsigned a = before & 15;
        const unsigned in = kind >> 5;
        bool boundary = true;
        if (before == ~0u)
            boundary = true;
        else if (a == gcb_cr && b == gcb_lf)
            boundary = false;
        else if ((a >= gcb_cr && a <= gcb_control) ||
                 (b >= gcb_cr && b <= gcb_control))
            boundary = true;
        else if ((a == gcb_l &&
                  (b == gcb_l || b == gcb_v || b == gcb_lv || b == gcb_lvt)) ||
                 ((a == gcb_lv || a == gcb_v) && (b == gcb_v || b == gcb_t)) ||
                 ((a == gcb_lvt || a == gcb_t) && b == gcb_t))
            boundary = false;
        else if (b == gcb_extend || b == gcb_zwj || b == gcb_spacingmark ||
                 a == gcb_prepend)
            boundary = false;
        else if ((conjunct == 2 && in == 1) || (joined && (kind & 16)))
            boundary = false;
        else if (b == gcb_regional_indicator && odd_flag)
            boundary = false;

        joined = pictograph && b == gcb_zwj;
        pictograph = (kind & 16) || (pictograph && b == gcb_extend);
        odd_flag = b == gcb_regional_indicator && (boundary || !odd_flag);
        if (in == 1)
            conjunct = 1;
        else if (in == 3 && conjunct)
            conjunct = 2;
        else if (in != 2)
            conjunct = 0;
        before = kind;
        return boundary;
    }
};
} // namespace

// The columns of [p, end), up to `most`; end is then where the last whole cluster ends
template <class Ch>
static size_t columns_of(const Ch *p, const Ch *&end, size_t most)
{
    const Ch *q = p;
    while (q != end && static_cast<size_t>(q - p) < most &&
           static_cast<make_unsigned_t<Ch>>(*q) < 0x80 && *q != '\r')
        ++q;
    if (q == end)
        return static_cast<size_t>(q - p);
    // (what comes next may belong to the last one)
    if (q != p)
        --q;
    auto columns = static_cast<size_t>(q - p);
    Clusters clusters;
    while (q != end) {
        char32_t c = 0;
        const int n = __format_decode(q, end, c);
        if (!n)
            c = 0xfffd;
        if (clusters.starts(grapheme_kind(c))) {
            const size_t width = find(wide, c) ? 2 : 1;
            if (columns + width > most) {
                end = q;
                break;
            }
            columns += width;
        }
        q += n ? n : 1;
    }
    return columns;
}
template <class Ch>
static void put_text(__format_sink<Ch> &s, const Ch *p, size_t n,
                     const __format_spec &f)
{
    if (!f.__width && f.__precision < 0) {
        put(s, p, n);
        return;
    }
    const Ch *end = p + n;
    const size_t columns = columns_of(
        p, end, f.__precision < 0 ? ~0ul : static_cast<size_t>(f.__precision));
    put_field(s, f, columns, '<',
              [&] { put(s, p, static_cast<size_t>(end - p)); });
}

// ---- numbers ----

static char upper(char c)
{
    return c >= 'a' && c <= 'z' ? static_cast<char>(c - 32) : c;
}
static int sign_of(const __format_spec &f, bool negative, char *to)
{
    if (!negative && f.__sign != '+' && f.__sign != ' ')
        return 0;
    *to = negative ? '-' : f.__sign;
    return 1;
}
// a sign and a prefix, zeros, and the digits, which write puts
template <class Ch, class Write>
static void put_number(__format_sink<Ch> &s, const __format_spec &f,
                       const char *sign, size_t signs, size_t size, bool zeros,
                       Write write)
{
    const auto width = static_cast<size_t>(f.__width);
    size_t zero = 0;
    if (zeros && f.__zero && !f.__align && width > signs + size)
        zero = width - signs - size;
    put_field(s, f, signs + zero + size, '>', [&] {
        put(s, sign, signs);
        put_fill(s, '0', zero);
        write();
    });
}

// the digits with the separators of a locale [facet.numpunct.virtuals]/3
template <class Ch>
static basic_string<Ch> grouped(const char *digits, size_t n,
                                const numpunct<Ch> &punct)
{
    const string groups = punct.grouping();
    basic_string<Ch> out;
    size_t group = 0;
    int left = groups.empty() ? 0 : groups[0];
    const bool some = left > 0 && left != numeric_limits<char>::max();
    for (size_t i = n; i--;) {
        if (some && left == 0) {
            out.push_back(punct.thousands_sep());
            if (group + 1 < groups.size())
                ++group;
            left = groups[group];
            if (left <= 0 || left == numeric_limits<char>::max())
                left = -1; // (no more)
        }
        out.push_back(static_cast<Ch>(digits[i]));
        if (left > 0)
            --left;
    }
    const size_t size = out.size();
    for (size_t i = 0; i != size / 2; ++i) {
        const Ch c = out[i];
        out[i] = out[size - 1 - i];
        out[size - 1 - i] = c;
    }
    return out;
}

template <class Ch>
static void put_char(__format_sink<Ch> &s, Ch c, const __format_spec &f)
{
    if (f.__width)
        put_text(s, &c, 1, f);
    else
        s.__put(c);
}
template <class Ch, class Word>
static void put_integer(__format_sink<Ch> &s, Word v, bool negative,
                        const __format_spec &f, const locale *l)
{
    if (f.__type == 'c') {
        // (of a signed charT the values up to its largest, which a negative one is not)
        const auto least = static_cast<Word>(
            -static_cast<__int128>(numeric_limits<Ch>::min()));
        const auto most = static_cast<Word>(numeric_limits<Ch>::max());
        if (v > (negative ? least : most))
            __throw_format_error("the value of an argument is no character");
        put_char(s, static_cast<Ch>(negative ? -v : v), f);
        return;
    }
    char sign[3];
    int signs = sign_of(f, negative, sign);
    int base = 10;
    switch (f.__type) {
    case 'b':
    case 'B':
        base = 2;
        break;
    case 'o':
        base = 8;
        break;
    case 'x':
    case 'X':
        base = 16;
        break;
    default:
        break;
    }
    if (f.__alternate && base != 10 && (base != 8 || v)) {
        sign[signs++] = '0';
        if (base != 8)
            sign[signs++] = f.__type;
    }
    char digits[128];
    const char *const end =
        __to_chars(digits, digits + sizeof digits, v, false, base).ptr;
    const auto n = static_cast<size_t>(end - digits);
    if (f.__type == 'X')
        for (size_t i = 0; i != n; ++i)
            digits[i] = upper(digits[i]);
    if (f.__local) {
        const locale here = l ? *l : locale();
        const basic_string<Ch> text =
            grouped(digits, n, use_facet<numpunct<Ch>>(here));
        put_number(s, f, sign, static_cast<size_t>(signs), text.size(), true,
                   [&] { put(s, text.data(), text.size()); });
        return;
    }
    if (!f.__width) {
        put(s, sign, static_cast<size_t>(signs));
        put(s, digits, n);
        return;
    }
    put_number(s, f, sign, static_cast<size_t>(signs), n, true,
               [&] { put(s, digits, n); });
}

template <class Ch, class Real>
static void put_real(__format_sink<Ch> &s, Real v, const __format_spec &f,
                     const locale *l)
{
    const char type =
        f.__type >= 'A' && f.__type <= 'G' ? f.__type + 32 : f.__type;
    int precision = f.__precision;
    if (precision < 0 && type && type != 'a')
        precision = 6;
    // (a sign, the digits before the point, and an exponent)
    const size_t need =
        static_cast<size_t>(precision < 0 ? 0 : precision) +
        (type == 'f' || (!type && precision < 0)
             ? static_cast<size_t>(numeric_limits<Real>::max_exponent10)
             : 0) +
        64;
    char small[512];
    string large;
    char *text = small;
    size_t space = sizeof small;
    if (need > space) {
        large.resize(need);
        text = large.data();
        space = need;
    }
    to_chars_result r;
    if (!type && precision < 0) {
        r = to_chars(text, text + space, v);
    } else {
        const chars_format how = type == 'a'   ? chars_format::hex
                                 : type == 'e' ? chars_format::scientific
                                 : type == 'f' ? chars_format::fixed
                                               : chars_format::general;
        r = precision < 0 ? to_chars(text, text + space, v, how)
                          : to_chars(text, text + space, v, how, precision);
    }
    const bool negative = *text == '-';
    if (negative)
        ++text;
    auto n = static_cast<size_t>(r.ptr - text);
    const bool finite = v - v == 0;
    size_t exponent = n; // where it is
    if (finite && type != 'f') {
        const char mark = type == 'a' ? 'p' : 'e';
        for (size_t i = 0; i != n; ++i)
            if (text[i] == mark)
                exponent = i;
    }
    size_t point = exponent;
    if (finite)
        for (size_t i = 0; i != exponent; ++i)
            if (text[i] == '.')
                point = i;
    // what # adds: a point, and the zeros that `general` leaves out
    bool adds_point = false;
    size_t zeros = 0;
    if (finite && f.__alternate) {
        adds_point = point == exponent;
        if (type == 'g') {
            size_t digits = 0;
            for (size_t i = 0; i != exponent; ++i)
                if (text[i] != '.' && (digits || text[i] != '0'))
                    ++digits;
            if (v == 0)
                digits = 1;
            const size_t wanted =
                precision ? static_cast<size_t>(precision) : 1;
            zeros = digits < wanted ? wanted - digits : 0;
        }
    }
    if (f.__type >= 'A' && f.__type <= 'G')
        for (size_t i = 0; i != n; ++i)
            text[i] = upper(text[i]);
    char sign[1];
    const auto signs = static_cast<size_t>(sign_of(f, negative, sign));
    if (f.__local && finite) {
        const locale here = l ? *l : locale();
        const auto &punct = use_facet<numpunct<Ch>>(here);
        const basic_string<Ch> whole =
            type == 'a' ? basic_string<Ch>(text, text + point)
                        : grouped(text, point, punct);
        const bool has_point = adds_point || point != exponent;
        put_number(s, f, sign, signs,
                   whole.size() + (n - point) + zeros + adds_point, true, [&] {
                       put(s, whole.data(), whole.size());
                       if (has_point)
                           s.__put(punct.decimal_point());
                       if (point != exponent)
                           put(s, text + point + 1, exponent - point - 1);
                       put_fill(s, '0', zeros);
                       put(s, text + exponent, n - exponent);
                   });
        return;
    }
    put_number(s, f, sign, signs, n + zeros + adds_point, finite, [&] {
        put(s, text, exponent);
        if (adds_point)
            s.__put('.');
        put_fill(s, '0', zeros);
        put(s, text + exponent, n - exponent);
    });
}

// ---- one value ----

// the value of a width or a precision that is an argument [format.string.std]/7
template <class Ch>
int __format_size_of(const __format_value<Ch> *args, size_t n, int i)
{
    if (static_cast<size_t>(i) >= n)
        __throw_format_error("a width or precision has an index that no "
                             "argument has");
    const __format_value<Ch> &v = args[i];
    unsigned long long x = 0;
    bool negative = false;
    switch (v.__k) {
    case __format_kind::__int:
        negative = v.__i < 0;
        x = static_cast<unsigned long long>(v.__i);
        break;
    case __format_kind::__unsigned:
        x = v.__u;
        break;
    case __format_kind::__long_long:
        negative = v.__l < 0;
        x = static_cast<unsigned long long>(v.__l);
        break;
    case __format_kind::__unsigned_long_long:
        x = v.__ul;
        break;
    default:
        __throw_format_error("the argument of a width or precision is no "
                             "integer");
    }
    if (negative || x > __INT_MAX__)
        __throw_format_error("the argument of a width or precision is negative "
                             "or too large");
    return static_cast<int>(x);
}
template <class Ch>
void __format_one(__format_sink<Ch> &s, const __format_value<Ch> &v,
                  const __format_spec &spec, const __format_value<Ch> *args,
                  size_t n, const locale *l)
{
    __format_spec f = spec;
    if (f.__width_arg >= 0)
        f.__width = __format_size_of(args, n, f.__width_arg);
    if (f.__precision_arg >= 0)
        f.__precision = __format_size_of(args, n, f.__precision_arg);
    const auto integer = [&](auto x) {
        using Word = conditional_t<(sizeof x > 8), unsigned __int128,
                                   unsigned long long>;
        const auto u = static_cast<Word>(x);
        const bool negative = x < 0;
        put_integer(s, negative ? -u : u, negative, f, l);
    };
    switch (v.__k) {
    case __format_kind::__bool:
        if (f.__type && f.__type != 's') {
            integer(static_cast<unsigned>(v.__b));
        } else if (f.__local) {
            const locale here = l ? *l : locale();
            const auto &punct = use_facet<numpunct<Ch>>(here);
            const basic_string<Ch> name =
                v.__b ? punct.truename() : punct.falsename();
            put_text(s, name.data(), name.size(), f);
        } else {
            const char *const name = v.__b ? "true" : "false";
            const size_t size = v.__b ? 4 : 5;
            put_field(s, f, size, '<', [&] { put(s, name, size); });
        }
        return;
    case __format_kind::__char:
        if (f.__type && f.__type != 'c')
            // (LWG 3932, P2909: as an unsigned number)
            integer(static_cast<make_unsigned_t<Ch>>(v.__c));
        else
            put_char(s, v.__c, f);
        return;
    case __format_kind::__int:
        integer(v.__i);
        return;
    case __format_kind::__unsigned:
        integer(v.__u);
        return;
    case __format_kind::__long_long:
        integer(v.__l);
        return;
    case __format_kind::__unsigned_long_long:
        integer(v.__ul);
        return;
    case __format_kind::__wide:
        integer(v.__i128);
        return;
    case __format_kind::__unsigned_wide:
        integer(v.__u128);
        return;
    case __format_kind::__float:
        put_real(s, v.__f, f, l);
        return;
    case __format_kind::__double:
        put_real(s, v.__d, f, l);
        return;
    case __format_kind::__long_double:
        put_real(s, v.__ld, f, l);
        return;
    case __format_kind::__c_string:
        if (!v.__s)
            __throw_format_error("the argument is a null pointer to a string");
        put_text(s, v.__s, char_traits<Ch>::length(v.__s), f);
        return;
    case __format_kind::__string:
        put_text(s, v.__t.__p, v.__t.__n, f);
        return;
    case __format_kind::__pointer:
        f.__alternate = true;
        f.__type = f.__type == 'P' ? 'X' : 'x';
        integer(reinterpret_cast<unsigned long>(v.__p));
        return;
    default:
        return;
    }
}

// ---- the whole string ----

template <class Ch>
void __format_all(
    __format_sink<Ch> &s, basic_string_view<Ch> format,
    basic_format_args<basic_format_context<__format_out<Ch>, Ch>> args,
    const locale *l)
{
    using Context = basic_format_context<__format_out<Ch>, Ch>;
    basic_format_parse_context<Ch> parse(format, args.__n);
    const Ch *b = parse.begin();
    const Ch *const e = parse.end();
    for (;;) {
        const Ch *q = b;
        while (q != e && *q != '{' && *q != '}')
            ++q;
        put(s, b, static_cast<size_t>(q - b));
        if (q == e)
            return;
        b = q + 1;
        if (b != e && *b == *q) {
            s.__put(*b++);
            continue;
        }
        if (*q == '}')
            __throw_format_error("a } in a format string is written }}");
        int i = 0;
        b = __format_index(b, e, parse, i);
        if (static_cast<size_t>(i) >= args.__n)
            __throw_format_error("a format string has an index that no "
                                 "argument has");
        const __format_value<Ch> &v = args.__a[i];
        const bool has = b != e && *b == ':';
        if (has)
            ++b;
        else if (b == e || *b != '}')
            __throw_format_error("a field of a format string does not end "
                                 "with }");
        if (v.__k == __format_kind::__handle) {
            parse.advance_to(b);
            Context c(__format_out<Ch>{&s}, args, l);
            reinterpret_cast<void (*)(basic_format_parse_context<Ch> &,
                                      Context &, const void *)>(v.__o.__f)(
                parse, c, v.__o.__p);
            b = parse.begin();
        } else {
            __format_spec f;
            if (has) {
                parse.advance_to(b);
                b = __format_parse(parse, f, v.__k);
            }
            __format_one(s, v, f, args.__a, args.__n, l);
        }
        if (b == e || *b != '}')
            __throw_format_error("a field of a format string does not end "
                                 "with }");
        ++b;
    }
}

namespace
{
template <class Ch> struct ToString : __format_sink<Ch> {
    basic_string<Ch> text;
    Ch m[512];
    ToString() : __format_sink<Ch>{m, m + 512, &take}
    {
    }
    static void take(__format_sink<Ch> *s)
    {
        static_cast<ToString *>(s)->empty();
    }
    void empty()
    {
        text.append(m, static_cast<size_t>(this->__p - m));
        this->__p = m;
    }
};
template <class Ch> struct ToCount : __format_sink<Ch> {
    size_t n = 0;
    Ch m[256];
    ToCount() : __format_sink<Ch>{m, m + 256, &take}
    {
    }
    static void take(__format_sink<Ch> *s)
    {
        static_cast<ToCount *>(s)->n += 256;
        s->__p = s->__e - 256;
    }
};
template <class Ch, class Args>
basic_string<Ch> to_string_of(basic_string_view<Ch> f, Args args,
                              const locale *l)
{
    ToString<Ch> s;
    __format_all(s, f, args, l);
    s.empty();
    return static_cast<basic_string<Ch> &&>(s.text);
}
template <class Ch, class Args>
size_t size_of_all(basic_string_view<Ch> f, Args args, const locale *l)
{
    ToCount<Ch> s;
    __format_all(s, f, args, l);
    return s.n + static_cast<size_t>(s.__p - s.m);
}
} // namespace
string vformat(string_view f, format_args a)
{
    return to_string_of(f, a, nullptr);
}
wstring vformat(wstring_view f, wformat_args a)
{
    return to_string_of(f, a, nullptr);
}
string vformat(const locale &l, string_view f, format_args a)
{
    return to_string_of(f, a, &l);
}
wstring vformat(const locale &l, wstring_view f, wformat_args a)
{
    return to_string_of(f, a, &l);
}
size_t __vformatted_size(string_view f, format_args a, const locale *l)
{
    return size_of_all(f, a, l);
}
size_t __vformatted_size(wstring_view f, wformat_args a, const locale *l)
{
    return size_of_all(f, a, l);
}

#define INSTANCES(Ch)                                                          \
    template int __format_size_of(const __format_value<Ch> *, size_t, int);    \
    template void __format_one(                                                \
        __format_sink<Ch> &, const __format_value<Ch> &,                       \
        const __format_spec &, const __format_value<Ch> *, size_t,             \
        const locale *);                                                       \
    template void __format_all(                                                \
        __format_sink<Ch> &, basic_string_view<Ch>,                            \
        basic_format_args<basic_format_context<__format_out<Ch>, Ch>>,         \
        const locale *);
INSTANCES(char)
INSTANCES(wchar_t)

} // namespace __v1
} // namespace std

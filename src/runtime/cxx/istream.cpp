// basic_istream and basic_iostream.
#include <errno.h>
#include <istream>
#include <limits>
#include <locale.h>
#include <locale>
#include <stdlib.h>

namespace std
{
inline namespace __v1
{

template <class Ch, class Tr>
basic_istream<Ch, Tr>::basic_istream(basic_streambuf<Ch, Tr> *b)
{
    this->init(b);
}
template <class Ch, class Tr> basic_istream<Ch, Tr>::~basic_istream() = default;
template <class Ch, class Tr>
basic_istream<Ch, Tr>::basic_istream(basic_istream &&o) : __n(o.__n)
{
    o.__n = 0;
    this->move(o);
}
template <class Ch, class Tr>
basic_istream<Ch, Tr> &basic_istream<Ch, Tr>::operator=(basic_istream &&o)
{
    swap(o);
    return *this;
}
template <class Ch, class Tr> void basic_istream<Ch, Tr>::swap(basic_istream &o)
{
    basic_ios<Ch, Tr>::swap(o);
    __v1::swap(__n, o.__n);
}

namespace
{
// what is white space in a locale
template <class Ch> class Space
{
    const ctype<Ch> *facet_;

  public:
    explicit Space(const locale &l)
        : facet_(l.__is_classic() ? nullptr : &use_facet<ctype<Ch>>(l))
    {
    }
    bool operator()(Ch c) const
    {
        return facet_ ? facet_->is(ctype_base::space, c)
                      : c == ' ' || (c >= '\t' && c <= '\r');
    }
};
} // namespace

// [istream.sentry]
template <class Ch, class Tr>
basic_istream<Ch, Tr>::sentry::sentry(basic_istream &i, bool noskipws)
    : __ok(false)
{
    if (!i.good()) {
        i.setstate(ios_base::failbit);
        return;
    }
    if (i.tie())
        i.tie()->flush();
    __iostate s = ios_base::goodbit;
    if (!noskipws && i.flags() & __fmt_skipws) {
        try {
            const locale l = i.getloc();
            const Space<Ch> space(l);
            basic_streambuf<Ch, Tr> *b = i.rdbuf();
            for (;;) {
                while (b->__g != b->__eg && space(*b->__g))
                    ++b->__g;
                if (b->__g != b->__eg)
                    break;
                const int_type c = b->sgetc();
                if (Tr::eq_int_type(c, Tr::eof())) {
                    s = ios_base::eofbit | ios_base::failbit;
                    break;
                }
                if (!space(Tr::to_char_type(c)))
                    break;
                b->sbumpc();
            }
        } catch (...) {
            i.__failed();
        }
    }
    if (s)
        i.setstate(s);
    __ok = i.good();
}

// ---- numbers [facet.num.get.virtuals] ----

namespace
{
// reads one character after the other, and knows of the end
template <class Ch, class Tr> struct Reader {
    basic_streambuf<Ch, Tr> *b;
    bool end = false;
    Ch c = Ch();

    explicit Reader(basic_streambuf<Ch, Tr> *x) : b(x)
    {
        look();
    }
    void look()
    {
        const typename Tr::int_type i = b->sgetc();
        end = Tr::eq_int_type(i, Tr::eof());
        c = end ? Ch() : Tr::to_char_type(i);
    }
    void next()
    {
        b->sbumpc();
        look();
    }
    bool is(char x) const
    {
        return !end && c == static_cast<Ch>(x);
    }
    int digit(int base) const
    {
        if (end)
            return -1;
        int d = -1;
        if (c >= '0' && c <= '9')
            d = static_cast<int>(c - '0');
        else if (c >= 'a' && c <= 'f')
            d = static_cast<int>(c - 'a') + 10;
        else if (c >= 'A' && c <= 'F')
            d = static_cast<int>(c - 'A') + 10;
        return d < base ? d : -1;
    }
};
// how the digits of a number are to be in groups, and how they were
struct Groups {
    string wanted;
    string seen;
    int count = 0;

    void separator()
    {
        seen += static_cast<char>(count < 127 ? count : 126);
        count = 0;
    }
    bool right()
    {
        if (seen.empty())
            return true;
        separator();
        size_t w = 0;
        for (size_t i = seen.size(); i--;) {
            const int k = static_cast<signed char>(wanted[w]);
            if (k > 0 && k != 127 &&
                (i ? seen[i] != k : seen[i] > k || !seen[i]))
                return false;
            if (w + 1 < wanted.size())
                ++w;
        }
        return true;
    }
};
template <class Ch> struct Punctuation {
    Ch point = Ch('.'), comma = Ch(',');
    Groups groups;
    explicit Punctuation(const locale &l)
    {
        if (l.__is_classic())
            return;
        const numpunct<Ch> &p = use_facet<numpunct<Ch>>(l);
        point = p.decimal_point();
        comma = p.thousands_sep();
        groups.wanted = p.grouping();
    }
};
struct Integer {
    unsigned long value = 0;
    bool minus = false, too_large = false, good = false;
};
template <class Ch, class Tr>
Integer read_integer(Reader<Ch, Tr> &r, int base, Punctuation<Ch> &p)
{
    Integer v;
    if (r.is('-') || r.is('+')) {
        v.minus = r.is('-');
        r.next();
    }
    if ((base == 0 || base == 16) && r.is('0')) {
        r.next();
        if (r.is('x') || r.is('X')) {
            r.next();
            base = 16;
        } else {
            v.good = true;
            ++p.groups.count;
            if (!base)
                base = 8;
        }
    }
    if (!base)
        base = 10;
    for (;; r.next()) {
        const int d = r.digit(base);
        if (d < 0) {
            if (!r.end && !p.groups.wanted.empty() && r.c == p.comma) {
                p.groups.separator();
                continue;
            }
            break;
        }
        v.good = true;
        ++p.groups.count;
        unsigned long next;
        if (__builtin_mul_overflow(v.value, static_cast<unsigned long>(base),
                                   &next) ||
            __builtin_add_overflow(next, static_cast<unsigned long>(d),
                                   &v.value))
            v.too_large = true;
    }
    if (!p.groups.right())
        v.good = false;
    return v;
}
// the number in ASCII, for strtod
template <class Ch, class Tr>
string read_floating(Reader<Ch, Tr> &r, Punctuation<Ch> &p)
{
    string s;
    const auto take = [&](char c) {
        s += c;
        r.next();
    };
    if (r.is('-') || r.is('+'))
        take(static_cast<char>(r.c));
    int base = 10;
    bool digits = false, point = false;
    if (r.is('0')) {
        take('0');
        digits = true;
        ++p.groups.count;
        if (r.is('x') || r.is('X')) {
            take('x');
            base = 16;
            digits = false;
        }
    }
    for (;;) {
        if (r.digit(base) >= 0) {
            digits = true;
            if (!point)
                ++p.groups.count;
            take(static_cast<char>(r.c));
        } else if (!point && !r.end && r.c == p.point) {
            point = true;
            take('.');
        } else if (!point && !r.end && !p.groups.wanted.empty() &&
                   r.c == p.comma) {
            p.groups.separator();
            r.next();
        } else {
            break;
        }
    }
    if (digits &&
        (base == 16 ? r.is('p') || r.is('P') : r.is('e') || r.is('E'))) {
        take(base == 16 ? 'p' : 'e');
        if (r.is('-') || r.is('+'))
            take(static_cast<char>(r.c));
        digits = false;
        while (r.digit(10) >= 0) {
            digits = true;
            take(static_cast<char>(r.c));
        }
    }
    if (!digits || !p.groups.right())
        s.clear();
    return s;
}
int base_of(const ios_base &i)
{
    const __fmtflags base = i.flags() & ios_base::basefield;
    return base == __fmt_oct ? 8 : base == __fmt_hex ? 16 : base ? 10 : 0;
}
} // namespace

// by the locale's own num_get, if a program gave it one; a short and an int by way of a long
template <class T>
using Via = conditional_t<__is_same(T, short) || __is_same(T, int), long, T>;
template <class Ch, class Tr, class T>
static bool get_by_facet(basic_istream<Ch, Tr> &i, T &v)
{
    if (i.flags() & __fmt_direct)
        return false;
    const locale l = i.getloc();
    if (l.__is_classic() || !l.__find(num_get<Ch>::id))
        return false;
    const typename basic_istream<Ch, Tr>::sentry ok(i);
    if (!ok)
        return true;
    __iostate state = ios_base::goodbit;
    try {
        Via<T> x{};
        use_facet<num_get<Ch>>(l).get(istreambuf_iterator<Ch>(i),
                                      istreambuf_iterator<Ch>(), i, state, x);
        if constexpr (!__is_same(Via<T>, T)) {
            using Limits = numeric_limits<T>;
            if (x < Limits::min() || x > Limits::max()) {
                state |= ios_base::failbit;
                x = x < 0 ? Limits::min() : Limits::max();
            }
        }
        v = static_cast<T>(x);
    } catch (...) {
        i.__failed();
    }
    if (state)
        i.setstate(state);
    return true;
}

// reads a number with f, which says what state it leaves
#define READ(...)                                                              \
    const sentry ok(*this);                                                    \
    if (ok) {                                                                  \
        __iostate state = ios_base::goodbit;                                   \
        try {                                                                  \
            const locale l = this->getloc();                                   \
            Reader<Ch, Tr> r(this->rdbuf());                                   \
            Punctuation<Ch> p(l);                                              \
            __VA_ARGS__;                                                       \
            if (r.end)                                                         \
                state |= ios_base::eofbit;                                     \
        } catch (...) {                                                        \
            this->__failed();                                                  \
        }                                                                      \
        if (state)                                                             \
            this->setstate(state);                                             \
    }                                                                          \
    return *this;

template <class Ch, class Tr, class T>
static __iostate read_to(Reader<Ch, Tr> &r, Punctuation<Ch> &p,
                         const ios_base &i, T &to)
{
    using Limits = numeric_limits<T>;
    const Integer v = read_integer(r, base_of(i), p);
    if (!v.good) {
        to = 0;
        return ios_base::failbit;
    }
    const unsigned long max = static_cast<unsigned long>(Limits::max());
    if (Limits::is_signed) {
        if (v.too_large || v.value > max + v.minus) {
            to = v.minus ? Limits::min() : Limits::max();
            return ios_base::failbit;
        }
    } else if (v.too_large || v.value > max) {
        to = Limits::max();
        return ios_base::failbit;
    }
    to = static_cast<T>(v.minus ? -v.value : v.value);
    return ios_base::goodbit;
}
#define INTEGER(Type)                                                          \
    template <class Ch, class Tr>                                              \
    basic_istream<Ch, Tr> &basic_istream<Ch, Tr>::operator>>(Type &v)          \
    {                                                                          \
        if (get_by_facet(*this, v))                                            \
            return *this;                                                      \
        READ(state = read_to(r, p, *this, v))                                  \
    }
INTEGER(short)
INTEGER(unsigned short)
INTEGER(int)
INTEGER(unsigned)
INTEGER(long)
INTEGER(unsigned long)
INTEGER(long long)
INTEGER(unsigned long long)

static locale_t c_locale()
{
    static const locale_t c = newlocale(LC_ALL_MASK, "C", nullptr);
    return c;
}
static void convert(const char *s, float &v)
{
    v = strtof_l(s, nullptr, c_locale());
}
static void convert(const char *s, double &v)
{
    v = strtod_l(s, nullptr, c_locale());
}
static void convert(const char *s, long double &v)
{
    v = strtold_l(s, nullptr, c_locale());
}
template <class T> static __iostate convert_all(const string &s, T &v)
{
    if (s.empty()) {
        v = 0;
        return ios_base::failbit;
    }
    convert(s.c_str(), v);
    const T max = numeric_limits<T>::max();
    if (v > max || v < -max) {
        v = v > 0 ? max : -max;
        return ios_base::failbit;
    }
    return ios_base::goodbit;
}
#define FLOATING(Type)                                                         \
    template <class Ch, class Tr>                                              \
    basic_istream<Ch, Tr> &basic_istream<Ch, Tr>::operator>>(Type &v)          \
    {                                                                          \
        if (get_by_facet(*this, v))                                            \
            return *this;                                                      \
        READ(state = convert_all(read_floating(r, p), v))                      \
    }
FLOATING(float)
FLOATING(double)
FLOATING(long double)

template <class Ch, class Tr>
basic_istream<Ch, Tr> &basic_istream<Ch, Tr>::operator>>(void *&v)
{
    if (get_by_facet(*this, v))
        return *this;
    READ(const Integer x = read_integer(r, 16, p);
         v = x.good ? reinterpret_cast<void *>(x.value) : nullptr;
         if (!x.good) state = ios_base::failbit)
}
template <class Ch, class Tr>
basic_istream<Ch, Tr> &basic_istream<Ch, Tr>::operator>>(bool &v)
{
    if (get_by_facet(*this, v))
        return *this;
    if (!(this->flags() & __fmt_boolalpha)) {
        READ(const Integer x = read_integer(r, base_of(*this), p);
             v = x.good && (x.value || x.too_large);
             if (!x.good || x.too_large || x.minus || x.value > 1) state =
                 ios_base::failbit)
    }
    READ(const numpunct<Ch> &n = use_facet<numpunct<Ch>>(l);
         const basic_string<Ch> names[2] = {n.falsename(), n.truename()};
         size_t k = 0; bool may[2] = {true, true};
         // (reads on while the character tells more)
         for (;;) {
             const bool whole0 = may[0] && k == names[0].size();
             const bool whole1 = may[1] && k == names[1].size();
             const bool on0 = may[0] && !whole0 && !r.end && names[0][k] == r.c;
             const bool on1 = may[1] && !whole1 && !r.end && names[1][k] == r.c;
             if (!on0 && !on1) {
                 v = whole1;
                 if (whole0 == whole1)
                     state = ios_base::failbit;
                 break;
             }
             may[0] = on0;
             may[1] = on1;
             ++k;
             r.next();
         })
}
#undef READ

// ---- characters ----

// runs the statements after a sentry, with the state to set at the end
#define RAW(noskipws, result, ...)                                             \
    const sentry ok(*this, noskipws);                                          \
    if (!ok)                                                                   \
        return result;                                                         \
    __iostate state = ios_base::goodbit;                                       \
    try {                                                                      \
        __VA_ARGS__;                                                           \
    } catch (...) {                                                            \
        this->__failed();                                                      \
    }                                                                          \
    if (state)                                                                 \
        this->setstate(state);                                                 \
    return result;

template <class Ch, class Tr>
basic_istream<Ch, Tr> &
basic_istream<Ch, Tr>::operator>>(basic_streambuf<Ch, Tr> *to)
{
    __n = 0;
    RAW(
        false, *this, for (;;) {
            const int_type c = this->rdbuf()->sgetc();
            if (Tr::eq_int_type(c, Tr::eof())) {
                state |= ios_base::eofbit;
                break;
            }
            if (!to ||
                Tr::eq_int_type(to->sputc(Tr::to_char_type(c)), Tr::eof()))
                break;
            this->rdbuf()->sbumpc();
            ++__n;
        } if (!__n) state |= ios_base::failbit)
}
template <class Ch, class Tr>
basic_istream<Ch, Tr> &basic_istream<Ch, Tr>::__get_one(Ch &to)
{
    RAW(false, *this, const int_type c = this->rdbuf()->sbumpc();
        if (Tr::eq_int_type(c, Tr::eof())) state =
            ios_base::eofbit | ios_base::failbit;
        else to = Tr::to_char_type(c))
}
template <class Ch, class Tr>
basic_istream<Ch, Tr> &basic_istream<Ch, Tr>::__get_word(void *to, __append put,
                                                         size_t max)
{
    RAW(
        false, *this, put(to, nullptr, 0);
        const streamsize width = this->width(0);
        if (width > 0 && static_cast<size_t>(width) < max) max =
            static_cast<size_t>(width);
        const locale l = this->getloc(); const Space<Ch> space(l);
        basic_streambuf<Ch, Tr> *b = this->rdbuf(); size_t n = 0;
        while (n != max) {
            const Ch *const start = b->__g;
            while (b->__g != b->__eg && n != max && !space(*b->__g)) {
                ++b->__g;
                ++n;
            }
            if (b->__g != start)
                put(to, start, static_cast<size_t>(b->__g - start));
            if (b->__g != b->__eg)
                break;
            if (n == max)
                break;
            const int_type i = b->sgetc();
            if (Tr::eq_int_type(i, Tr::eof())) {
                state |= ios_base::eofbit;
                break;
            }
            // (a buffer that has no get area gives one at a time)
            if (b->__g == b->__eg) {
                const Ch c = Tr::to_char_type(i);
                if (space(c))
                    break;
                put(to, &c, 1);
                ++n;
                b->sbumpc();
            }
        } if (!n) state |= ios_base::failbit)
}
template <class Ch, class Tr>
basic_istream<Ch, Tr> &basic_istream<Ch, Tr>::__get_word(Ch *s, size_t max)
{
    struct Place {
        Ch *p;
    } place{s};
    *s = Ch();
    __get_word(
        &place,
        [](void *to, const Ch *p, size_t n) {
            Place &at = *static_cast<Place *>(to);
            if (p)
                Tr::copy(at.p, p, n);
            at.p += n;
            *at.p = Ch();
        },
        max - 1);
    return *this;
}
template <class Ch, class Tr>
basic_istream<Ch, Tr> &basic_istream<Ch, Tr>::__get_line(void *to, __append put,
                                                         size_t max, Ch d)
{
    RAW(
        true, *this, put(to, nullptr, 0);
        basic_streambuf<Ch, Tr> *b = this->rdbuf(); size_t n = 0;
        bool any = false; for (;;) {
            if (size_t there = static_cast<size_t>(b->__eg - b->__g)) {
                if (there > max - n)
                    there = max - n;
                const Ch *const found = Tr::find(b->__g, there, d);
                const size_t k =
                    found ? static_cast<size_t>(found - b->__g) : there;
                if (k)
                    put(to, b->__g, k);
                n += k;
                b->__g += k + (found != nullptr);
                any = true;
                if (found)
                    break;
            }
            if (n == max) {
                state |= ios_base::failbit;
                break;
            }
            const int_type i = b->sgetc();
            if (Tr::eq_int_type(i, Tr::eof())) {
                state |= any ? ios_base::eofbit
                             : ios_base::eofbit | ios_base::failbit;
                break;
            }
            if (b->__g == b->__eg) {
                const Ch c = Tr::to_char_type(i);
                b->sbumpc();
                any = true;
                if (Tr::eq(c, d))
                    break;
                put(to, &c, 1);
                ++n;
            }
        })
}
template <class Ch, class Tr> typename Tr::int_type basic_istream<Ch, Tr>::get()
{
    __n = 0;
    int_type c = Tr::eof();
    RAW(true, c, c = this->rdbuf()->sbumpc();
        if (Tr::eq_int_type(c, Tr::eof())) state =
            ios_base::eofbit | ios_base::failbit;
        else __n = 1)
}
template <class Ch, class Tr>
basic_istream<Ch, Tr> &basic_istream<Ch, Tr>::get(Ch &to)
{
    const int_type c = get();
    if (!Tr::eq_int_type(c, Tr::eof()))
        to = Tr::to_char_type(c);
    return *this;
}
template <class Ch, class Tr>
basic_istream<Ch, Tr> &basic_istream<Ch, Tr>::get(Ch *s, streamsize max, Ch d)
{
    __n = 0;
    if (max > 0)
        *s = Ch();
    RAW(
        true, *this, basic_streambuf<Ch, Tr> *b = this->rdbuf();
        while (__n < max - 1) {
            const int_type c = b->sgetc();
            if (Tr::eq_int_type(c, Tr::eof())) {
                state |= ios_base::eofbit;
                break;
            }
            if (Tr::eq(Tr::to_char_type(c), d))
                break;
            s[__n++] = Tr::to_char_type(c);
            s[__n] = Ch();
            b->sbumpc();
        } if (!__n) state |= ios_base::failbit)
}
template <class Ch, class Tr>
basic_istream<Ch, Tr> &basic_istream<Ch, Tr>::get(basic_streambuf<Ch, Tr> &to,
                                                  Ch d)
{
    __n = 0;
    RAW(
        true, *this, for (;;) {
            const int_type c = this->rdbuf()->sgetc();
            if (Tr::eq_int_type(c, Tr::eof())) {
                state |= ios_base::eofbit;
                break;
            }
            if (Tr::eq(Tr::to_char_type(c), d) ||
                Tr::eq_int_type(to.sputc(Tr::to_char_type(c)), Tr::eof()))
                break;
            this->rdbuf()->sbumpc();
            ++__n;
        } if (!__n) state |= ios_base::failbit)
}
template <class Ch, class Tr>
basic_istream<Ch, Tr> &basic_istream<Ch, Tr>::getline(Ch *s, streamsize max,
                                                      Ch d)
{
    __n = 0;
    if (max > 0)
        *s = Ch();
    RAW(
        true, *this, basic_streambuf<Ch, Tr> *b = this->rdbuf();
        streamsize k = 0; for (;;) {
            const int_type c = b->sgetc();
            if (Tr::eq_int_type(c, Tr::eof())) {
                state |= ios_base::eofbit;
                break;
            }
            if (Tr::eq(Tr::to_char_type(c), d)) {
                b->sbumpc();
                ++__n;
                break;
            }
            if (k >= max - 1) {
                state |= ios_base::failbit;
                break;
            }
            s[k++] = Tr::to_char_type(c);
            s[k] = Ch();
            b->sbumpc();
            ++__n;
        } if (!__n) state |= ios_base::failbit)
}
template <class Ch, class Tr>
basic_istream<Ch, Tr> &basic_istream<Ch, Tr>::ignore(streamsize max, int_type d)
{
    __n = 0;
    RAW(
        true, *this,
        while (max == numeric_limits<streamsize>::max() || __n < max) {
            const int_type c = this->rdbuf()->sbumpc();
            if (Tr::eq_int_type(c, Tr::eof())) {
                state |= ios_base::eofbit;
                break;
            }
            ++__n;
            if (Tr::eq_int_type(c, d))
                break;
        })
}
template <class Ch, class Tr>
typename Tr::int_type basic_istream<Ch, Tr>::peek()
{
    __n = 0;
    int_type c = Tr::eof();
    RAW(true, c, c = this->rdbuf()->sgetc();
        if (Tr::eq_int_type(c, Tr::eof())) state = ios_base::eofbit)
}
template <class Ch, class Tr>
basic_istream<Ch, Tr> &basic_istream<Ch, Tr>::read(Ch *s, streamsize n)
{
    __n = 0;
    RAW(true, *this, __n = this->rdbuf()->sgetn(s, n);
        if (__n != n) state = ios_base::eofbit | ios_base::failbit)
}
template <class Ch, class Tr>
streamsize basic_istream<Ch, Tr>::readsome(Ch *s, streamsize n)
{
    __n = 0;
    RAW(true, __n, const streamsize there = this->rdbuf()->in_avail();
        if (there < 0) state = ios_base::eofbit;
        else if (there > 0) __n =
            this->rdbuf()->sgetn(s, n < there ? n : there))
}
template <class Ch, class Tr>
basic_istream<Ch, Tr> &basic_istream<Ch, Tr>::putback(Ch c)
{
    __n = 0;
    this->clear(this->rdstate() & ~ios_base::eofbit);
    RAW(true, *this,
        if (Tr::eq_int_type(this->rdbuf()->sputbackc(c), Tr::eof())) state =
            ios_base::badbit)
}
template <class Ch, class Tr>
basic_istream<Ch, Tr> &basic_istream<Ch, Tr>::unget()
{
    __n = 0;
    this->clear(this->rdstate() & ~ios_base::eofbit);
    RAW(true, *this,
        if (Tr::eq_int_type(this->rdbuf()->sungetc(), Tr::eof())) state =
            ios_base::badbit)
}
template <class Ch, class Tr> int basic_istream<Ch, Tr>::sync()
{
    int result = -1;
    RAW(true, result, result = this->rdbuf()->pubsync();
        if (result == -1) state = ios_base::badbit)
}
template <class Ch, class Tr>
typename Tr::pos_type basic_istream<Ch, Tr>::tellg()
{
    return this->fail() ? pos_type(off_type(-1))
                        : this->rdbuf()->pubseekoff(0, __seek_cur, __mode_in);
}
template <class Ch, class Tr>
basic_istream<Ch, Tr> &basic_istream<Ch, Tr>::seekg(pos_type p)
{
    this->clear(this->rdstate() & ~ios_base::eofbit);
    if (!this->fail() &&
        this->rdbuf()->pubseekpos(p, __mode_in) == pos_type(off_type(-1)))
        this->setstate(ios_base::failbit);
    return *this;
}
template <class Ch, class Tr>
basic_istream<Ch, Tr> &basic_istream<Ch, Tr>::seekg(off_type n, __seekdir d)
{
    this->clear(this->rdstate() & ~ios_base::eofbit);
    if (!this->fail() &&
        this->rdbuf()->pubseekoff(n, d, __mode_in) == pos_type(off_type(-1)))
        this->setstate(ios_base::failbit);
    return *this;
}
template <class Ch, class Tr>
basic_istream<Ch, Tr> &ws(basic_istream<Ch, Tr> &i)
{
    const typename basic_istream<Ch, Tr>::sentry ok(i, true);
    if (!ok)
        return i;
    const locale l = i.getloc();
    const Space<Ch> space(l);
    for (;;) {
        const typename Tr::int_type c = i.rdbuf()->sgetc();
        if (Tr::eq_int_type(c, Tr::eof())) {
            i.setstate(ios_base::eofbit);
            break;
        }
        if (!space(Tr::to_char_type(c)))
            break;
        i.rdbuf()->sbumpc();
    }
    return i;
}

template <class Ch, class Tr>
basic_iostream<Ch, Tr>::basic_iostream(basic_streambuf<Ch, Tr> *b)
    : basic_istream<Ch, Tr>(b), basic_ostream<Ch, Tr>(b)
{
}
template <class Ch, class Tr>
basic_iostream<Ch, Tr>::~basic_iostream() = default;
// (the base they share moves once)
template <class Ch, class Tr>
basic_iostream<Ch, Tr>::basic_iostream(basic_iostream &&o)
    : basic_istream<Ch, Tr>(static_cast<basic_istream<Ch, Tr> &&>(o)),
      basic_ostream<Ch, Tr>(static_cast<basic_streambuf<Ch, Tr> *>(nullptr))
{
    this->move(o);
}
template <class Ch, class Tr>
basic_iostream<Ch, Tr> &basic_iostream<Ch, Tr>::operator=(basic_iostream &&o)
{
    swap(o);
    return *this;
}
template <class Ch, class Tr>
void basic_iostream<Ch, Tr>::swap(basic_iostream &o)
{
    basic_istream<Ch, Tr>::swap(o);
}
template class basic_istream<char>;
template class basic_istream<wchar_t>;
template class basic_iostream<char>;
template class basic_iostream<wchar_t>;
template istream &ws(istream &);
template wistream &ws(wistream &);

} // namespace __v1
} // namespace std

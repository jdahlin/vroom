// basic_ostream: numbers and text in the width of a stream.
#include <locale.h>
#include <locale>
#include <ostream>
#include <stdio.h>

namespace std
{
inline namespace __v1
{

template <class Ch, class Tr>
basic_ostream<Ch, Tr>::basic_ostream(basic_streambuf<Ch, Tr> *b)
{
    this->init(b);
}
template <class Ch, class Tr> basic_ostream<Ch, Tr>::~basic_ostream() = default;
template <class Ch, class Tr>
basic_ostream<Ch, Tr>::basic_ostream(basic_ostream &&o)
{
    this->move(o);
}
template <class Ch, class Tr>
basic_ostream<Ch, Tr> &basic_ostream<Ch, Tr>::operator=(basic_ostream &&o)
{
    swap(o);
    return *this;
}
template <class Ch, class Tr> void basic_ostream<Ch, Tr>::swap(basic_ostream &o)
{
    basic_ios<Ch, Tr>::swap(o);
}

// [ostream.sentry]
template <class Ch, class Tr>
basic_ostream<Ch, Tr>::sentry::sentry(basic_ostream &o) : __o(o)
{
    if (o.good() && o.tie())
        o.tie()->flush();
    __ok = o.good();
    if (!__ok)
        o.setstate(ios_base::failbit);
}
template <class Ch, class Tr> basic_ostream<Ch, Tr>::sentry::~sentry()
{
    if (!(__o.flags() & __fmt_unitbuf) || !__o.good() || uncaught_exceptions())
        return;
    bool failed;
    try {
        failed = __o.rdbuf()->pubsync() == -1;
    } catch (...) {
        failed = true;
    }
    if (failed) {
        try {
            __o.setstate(ios_base::badbit);
        } catch (...) { // (a destructor does not throw)
        }
    }
}

// n characters and what fills them up to the width, in one call of the buffer; at is where the filling goes when it is
// internal
template <class Ch, class Tr>
static void put_field(basic_ostream<Ch, Tr> &o, const Ch *s, size_t n,
                      size_t at)
{
    const typename basic_ostream<Ch, Tr>::sentry ok(o);
    if (!ok)
        return;
    bool done = true;
    try {
        const streamsize width = o.width(0);
        basic_streambuf<Ch, Tr> *b = o.rdbuf();
        if (width <= static_cast<streamsize>(n)) {
            done = b->sputn(s, static_cast<streamsize>(n)) ==
                   static_cast<streamsize>(n);
        } else {
            const __fmtflags adjust = o.flags() & ios_base::adjustfield;
            if (adjust == __fmt_left)
                at = n;
            else if (adjust != __fmt_internal)
                at = 0;
            basic_string<Ch, Tr> field;
            field.reserve(static_cast<size_t>(width));
            field.append(s, at);
            field.append(static_cast<size_t>(width) - n, o.fill());
            field.append(s + at, n - at);
            done = b->sputn(field.data(), width) == width;
        }
    } catch (...) {
        o.__failed();
    }
    if (!done)
        o.setstate(ios_base::badbit);
}
template <class Ch, class Tr>
basic_ostream<Ch, Tr> &basic_ostream<Ch, Tr>::__put_text(const Ch *s, size_t n)
{
    put_field(*this, s, n, 0);
    return *this;
}

// commas in the whole part of a number, which starts at s [facet.num.put.virtuals], and nothing when there are to be none
static string grouped(const char *s, size_t whole, const string &grouping)
{
    string r;
    size_t g = 0;
    while (whole && g < grouping.size()) {
        const int k = static_cast<signed char>(grouping[g]);
        if (k <= 0 || k == 127 || whole <= static_cast<size_t>(k))
            break;
        whole -= static_cast<size_t>(k);
        r.insert(0, s + whole, static_cast<size_t>(k));
        r.insert(0, ",");
        if (g + 1 < grouping.size())
            ++g;
    }
    return r.insert(0, s, whole);
}
// a number that is written in ASCII: its first at characters are the sign and 0x
template <class Ch, class Tr>
static void put_number(basic_ostream<Ch, Tr> &o, const char *s, size_t n,
                       size_t at, bool groups)
{
    string other;
    Ch point = Ch('.'), comma = Ch(',');
    const locale l = o.getloc();
    if (!l.__is_classic()) {
        const numpunct<Ch> &p = use_facet<numpunct<Ch>>(l);
        point = p.decimal_point();
        comma = p.thousands_sep();
        size_t whole = at;
        while (groups && whole != n && s[whole] >= '0' && s[whole] <= 'f' &&
               s[whole] != 'e')
            ++whole;
        if (const string g = p.grouping(); groups && !g.empty()) {
            other.assign(s, at);
            other += grouped(s + at, whole - at, g);
            other.append(s + whole, n - whole);
            s = other.data();
            n = other.size();
        }
    }
    if constexpr (sizeof(Ch) == 1) {
        if (point == '.' && other.empty())
            return put_field(o, s, n, at);
    }
    basic_string<Ch, Tr> w(n, Ch());
    for (size_t i = 0; i != n; ++i)
        w[i] = s[i] == '.'   ? point
               : s[i] == ',' ? comma
                             : static_cast<Ch>(s[i]);
    put_field(o, w.data(), n, at);
}

// by the locale's own num_put, if a program gave it one
template <class Ch, class Tr, class T>
static bool put_by_facet(basic_ostream<Ch, Tr> &o, T v)
{
    if (o.flags() & __fmt_direct)
        return false;
    const locale l = o.getloc();
    if (l.__is_classic() || !l.__find(num_put<Ch>::id))
        return false;
    const typename basic_ostream<Ch, Tr>::sentry ok(o);
    if (!ok)
        return true;
    bool failed = false;
    try {
        failed = use_facet<num_put<Ch>>(l)
                     .put(ostreambuf_iterator<Ch>(o), o, o.fill(), v)
                     .failed();
    } catch (...) {
        o.__failed();
    }
    if (failed)
        o.setstate(ios_base::badbit);
    return true;
}

static constexpr char pairs[] =
    "00010203040506070809101112131415161718192021222324252627282930313233343536"
    "37383940414243444546474849505152535455565758596061626364656667686970717273"
    "7475767778798081828384858687888990919293949596979899";
template <class Ch, class Tr>
static void put_integer(basic_ostream<Ch, Tr> &o, unsigned long v, bool minus,
                        bool is_signed)
{
    char text[80];
    char *const end = text + sizeof text, *p = end;
    const __fmtflags f = o.flags(), base = f & ios_base::basefield;
    size_t at = 0;
    if (base == __fmt_hex) {
        const bool upper = f & __fmt_uppercase;
        const char *digits = upper ? "0123456789ABCDEF" : "0123456789abcdef";
        unsigned long x = v;
        do
            *--p = digits[x & 15];
        while (x >>= 4);
        if (f & __fmt_showbase && v) {
            *--p = upper ? 'X' : 'x';
            *--p = '0';
            at = 2;
        }
    } else if (base == __fmt_oct) {
        unsigned long x = v;
        do
            *--p = static_cast<char>('0' + (x & 7));
        while (x >>= 3);
        if (f & __fmt_showbase && v)
            *--p = '0';
    } else {
        for (; v >= 100; v /= 100) {
            p -= 2;
            __builtin_memcpy(p, pairs + v % 100 * 2, 2);
        }
        if (v >= 10) {
            p -= 2;
            __builtin_memcpy(p, pairs + v * 2, 2);
        } else {
            *--p = static_cast<char>('0' + v);
        }
        if (minus) {
            *--p = '-';
            at = 1;
        } else if (is_signed && f & __fmt_showpos) {
            *--p = '+';
            at = 1;
        }
    }
    put_number(o, p, static_cast<size_t>(end - p), at, true);
}
template <class Ch, class Tr>
basic_ostream<Ch, Tr> &basic_ostream<Ch, Tr>::operator<<(unsigned long v)
{
    if (!put_by_facet(*this, v))
        put_integer(*this, v, false, false);
    return *this;
}
template <class Ch, class Tr>
basic_ostream<Ch, Tr> &basic_ostream<Ch, Tr>::operator<<(long v)
{
    if (put_by_facet(*this, v))
        return *this;
    const __fmtflags base = this->flags() & ios_base::basefield;
    const bool minus = v < 0 && base != __fmt_hex && base != __fmt_oct;
    const unsigned long u = static_cast<unsigned long>(v);
    put_integer(*this, minus ? -u : u, minus, true);
    return *this;
}
template <class Ch, class Tr>
basic_ostream<Ch, Tr> &basic_ostream<Ch, Tr>::operator<<(bool v)
{
    if (put_by_facet(*this, v))
        return *this;
    if (!(this->flags() & __fmt_boolalpha))
        return *this << static_cast<long>(v);
    const locale l = this->getloc();
    const numpunct<Ch> &p = use_facet<numpunct<Ch>>(l);
    const basic_string<Ch> name = v ? p.truename() : p.falsename();
    return __put_text(name.data(), name.size());
}

// as printf writes it, in the locale "C"
template <class Ch, class Tr, class T>
static void put_floating(basic_ostream<Ch, Tr> &o, T v)
{
    const __fmtflags f = o.flags(), how = f & ios_base::floatfield;
    char format[12], *q = format;
    *q++ = '%';
    if (f & __fmt_showpos)
        *q++ = '+';
    if (f & __fmt_showpoint)
        *q++ = '#';
    const bool hex = how == ios_base::floatfield;
    if (!hex) {
        *q++ = '.';
        *q++ = '*';
    }
    if (sizeof(T) > sizeof(double))
        *q++ = 'L';
    const bool upper = f & __fmt_uppercase;
    *q++ = hex                       ? (upper ? 'A' : 'a')
           : how == __fmt_fixed      ? (upper ? 'F' : 'f')
           : how == __fmt_scientific ? (upper ? 'E' : 'e')
                                     : (upper ? 'G' : 'g');
    *q = 0;
    static const locale_t c = newlocale(LC_ALL_MASK, "C", nullptr);
    const int precision = static_cast<int>(o.precision());
    const auto print = [&](char *to, size_t size) {
        return hex ? snprintf(to, size, format, v)
                   : snprintf(to, size, format, precision, v);
    };
    char small[128];
    string large;
    char *text = small;
    const locale_t old = uselocale(c);
    const int n = print(small, sizeof small);
    if (n >= static_cast<int>(sizeof small)) {
        large.resize(static_cast<size_t>(n) + 1);
        text = large.data();
        print(text, static_cast<size_t>(n) + 1);
    }
    uselocale(old);
    size_t at = *text == '-' || *text == '+';
    if (hex && text[at] == '0')
        at += 2;
    put_number(o, text, static_cast<size_t>(n), at, !hex && v - v == 0);
}
template <class Ch, class Tr>
basic_ostream<Ch, Tr> &basic_ostream<Ch, Tr>::operator<<(double v)
{
    if (!put_by_facet(*this, v))
        put_floating(*this, v);
    return *this;
}
template <class Ch, class Tr>
basic_ostream<Ch, Tr> &basic_ostream<Ch, Tr>::operator<<(long double v)
{
    if (!put_by_facet(*this, v))
        put_floating(*this, v);
    return *this;
}
template <class Ch, class Tr>
basic_ostream<Ch, Tr> &basic_ostream<Ch, Tr>::operator<<(const void *p)
{
    if (put_by_facet(*this, p))
        return *this;
    const __fmtflags old = this->flags();
    this->flags((old & ~(ios_base::basefield | __fmt_uppercase)) | __fmt_hex |
                __fmt_showbase);
    put_integer(*this, reinterpret_cast<unsigned long>(p), false, false);
    this->flags(old);
    return *this;
}
template <class Ch, class Tr>
basic_ostream<Ch, Tr> &basic_ostream<Ch, Tr>::operator<<(nullptr_t)
{
    static constexpr Ch s[] = {'n', 'u', 'l', 'l', 'p', 't', 'r'};
    return __put_text(s, 7);
}
template <class Ch, class Tr>
basic_ostream<Ch, Tr> &
basic_ostream<Ch, Tr>::operator<<(basic_streambuf<Ch, Tr> *b)
{
    const sentry ok(*this);
    if (!ok)
        return *this;
    if (!b) {
        this->setstate(ios_base::badbit);
        return *this;
    }
    size_t n = 0;
    try {
        for (;;) {
            // (what is in the buffer of b goes in one piece)
            if (const streamsize there = b->in_avail(); there > 1) {
                Ch piece[1024];
                const streamsize k =
                    b->sgetn(piece, there < 1024 ? there : 1024);
                if (k > 0) {
                    const streamsize put = this->rdbuf()->sputn(piece, k);
                    n += static_cast<size_t>(put);
                    if (put != k)
                        break;
                    continue;
                }
            }
            const typename Tr::int_type c = b->sgetc();
            if (Tr::eq_int_type(c, Tr::eof()) ||
                Tr::eq_int_type(this->rdbuf()->sputc(Tr::to_char_type(c)),
                                Tr::eof()))
                break;
            b->sbumpc();
            ++n;
        }
    } catch (...) {
        this->__failed();
    }
    if (!n)
        this->setstate(ios_base::failbit);
    return *this;
}

// [ostream.unformatted]
template <class Ch, class Tr>
basic_ostream<Ch, Tr> &basic_ostream<Ch, Tr>::write(const Ch *s, streamsize n)
{
    const sentry ok(*this);
    if (!ok)
        return *this;
    bool done = true;
    try {
        done = this->rdbuf()->sputn(s, n) == n;
    } catch (...) {
        this->__failed();
    }
    if (!done)
        this->setstate(ios_base::badbit);
    return *this;
}
template <class Ch, class Tr>
basic_ostream<Ch, Tr> &basic_ostream<Ch, Tr>::put(Ch c)
{
    return write(&c, 1);
}
template <class Ch, class Tr>
basic_ostream<Ch, Tr> &basic_ostream<Ch, Tr>::flush()
{
    if (!this->rdbuf() || !this->good())
        return *this;
    bool done = true;
    try {
        done = this->rdbuf()->pubsync() != -1;
    } catch (...) {
        this->__failed();
    }
    if (!done)
        this->setstate(ios_base::badbit);
    return *this;
}
template <class Ch, class Tr>
typename Tr::pos_type basic_ostream<Ch, Tr>::tellp()
{
    return this->fail() ? pos_type(off_type(-1))
                        : this->rdbuf()->pubseekoff(0, __seek_cur, __mode_out);
}
template <class Ch, class Tr>
basic_ostream<Ch, Tr> &basic_ostream<Ch, Tr>::seekp(pos_type p)
{
    if (!this->fail() &&
        this->rdbuf()->pubseekpos(p, __mode_out) == pos_type(off_type(-1)))
        this->setstate(ios_base::failbit);
    return *this;
}
template <class Ch, class Tr>
basic_ostream<Ch, Tr> &basic_ostream<Ch, Tr>::seekp(off_type n, __seekdir d)
{
    if (!this->fail() &&
        this->rdbuf()->pubseekoff(n, d, __mode_out) == pos_type(off_type(-1)))
        this->setstate(ios_base::failbit);
    return *this;
}

template <class Ch, class Tr>
basic_ostream<Ch, Tr> &operator<<(basic_ostream<Ch, Tr> &o, const char *s)
{
    basic_string<Ch, Tr> w;
    for (; *s; ++s)
        w += o.widen(*s);
    return o.__put_text(w.data(), w.size());
}
template <class Ch, class Tr>
basic_ostream<Ch, Tr> &endl(basic_ostream<Ch, Tr> &o)
{
    o.put(o.widen('\n'));
    return o.flush();
}
template <class Ch, class Tr>
basic_ostream<Ch, Tr> &ends(basic_ostream<Ch, Tr> &o)
{
    return o.put(Ch());
}
template <class Ch, class Tr>
basic_ostream<Ch, Tr> &flush(basic_ostream<Ch, Tr> &o)
{
    return o.flush();
}
template class basic_ostream<char>;
template class basic_ostream<wchar_t>;
template wostream &operator<<(wostream &, const char *);
template ostream &endl(ostream &);
template wostream &endl(wostream &);
template ostream &ends(ostream &);
template wostream &ends(wostream &);
template ostream &flush(ostream &);
template wostream &flush(wostream &);

} // namespace __v1
} // namespace std

// ios_base, basic_ios and basic_streambuf.
#include <ios>
#include <locale>
#include <ostream>
#include <string.h>
#include <vector>

namespace std
{
inline namespace __v1
{

// ---- errors ----

namespace
{
class stream_category : public error_category
{
  public:
    constexpr stream_category() = default;
    const char *name() const noexcept override
    {
        return "iostream";
    }
    string message(int v) const override
    {
        return v == 1 ? "a stream failed" : strerror(v);
    }
};
template <class T> union Forever {
    T value;
    constexpr Forever() : value()
    {
    }
    ~Forever()
    {
    }
};
constinit Forever<stream_category> category;
} // namespace
const error_category &iostream_category() noexcept
{
    return category.value;
}
ios_base::failure::failure(const string &s, const error_code &e)
    : system_error(e, s)
{
}
ios_base::failure::failure(const char *s, const error_code &e)
    : system_error(e, s)
{
}
ios_base::failure::~failure() noexcept = default;

// ---- ios_base ----

struct ios_base::__extra {
    struct Callback {
        event_callback f;
        int i;
    };
    vector<Callback> callbacks;
    vector<long> numbers;
    vector<void *> pointers;
    long no_number = 0; // what iword(-1) and the like give
    void *no_pointer = nullptr;
};
ios_base::ios_base() = default;
ios_base::~ios_base()
{
    if (__more) {
        __call(erase_event);
        delete __more;
    }
}
void ios_base::__call(event e)
{
    if (__more)
        for (size_t i = __more->callbacks.size(); i--;)
            __more->callbacks[i].f(e, *this, __more->callbacks[i].i);
}
ios_base::__extra &ios_base::__words()
{
    if (!__more)
        __more = new __extra;
    return *__more;
}
void ios_base::register_callback(event_callback f, int i)
{
    __words().callbacks.push_back({f, i});
}
int ios_base::xalloc()
{
    static int next;
    return __atomic_fetch_add(&next, 1, __ATOMIC_RELAXED);
}
long &ios_base::iword(int i)
{
    __extra &x = __words();
    if (i < 0) {
        __st |= badbit;
        return x.no_number = 0;
    }
    if (x.numbers.size() <= static_cast<size_t>(i))
        x.numbers.resize(static_cast<size_t>(i) + 1);
    return x.numbers[static_cast<size_t>(i)];
}
void *&ios_base::pword(int i)
{
    __extra &x = __words();
    if (i < 0) {
        __st |= badbit;
        return x.no_pointer = nullptr;
    }
    if (x.pointers.size() <= static_cast<size_t>(i))
        x.pointers.resize(static_cast<size_t>(i) + 1);
    return x.pointers[static_cast<size_t>(i)];
}
locale ios_base::imbue(const locale &l)
{
    const locale old = __loc;
    __loc = l;
    __call(imbue_event);
    return old;
}
void ios_base::__copy(const ios_base &o)
{
    __fl = o.__fl;
    __prec = o.__prec;
    __wide = o.__wide;
    __loc = o.__loc;
    __extra *x = o.__more ? new __extra(*o.__more) : nullptr;
    delete __more;
    __more = x;
}
void ios_base::__swap(ios_base &o) noexcept
{
    __v1::swap(__fl, o.__fl);
    __v1::swap(__st, o.__st);
    __v1::swap(__ex, o.__ex);
    __v1::swap(__prec, o.__prec);
    __v1::swap(__wide, o.__wide);
    __v1::swap(__more, o.__more);
    const locale l = __loc;
    __loc = o.__loc;
    o.__loc = l;
}

// ---- basic_ios ----

template <class Ch, class Tr> basic_ios<Ch, Tr>::basic_ios() = default;
template <class Ch, class Tr> basic_ios<Ch, Tr>::~basic_ios() = default;
template <class Ch, class Tr>
void basic_ios<Ch, Tr>::init(basic_streambuf<Ch, Tr> *b)
{
    __buf = b;
    __st = b ? goodbit : badbit;
}
template <class Ch, class Tr> void basic_ios<Ch, Tr>::clear(iostate s)
{
    __st = __buf ? s : s | badbit;
    if (__st & __ex)
        throw failure("ios_base::clear");
}
template <class Ch, class Tr> void basic_ios<Ch, Tr>::__failed()
{
    __st |= badbit;
    if (__ex & badbit)
        throw;
}
template <class Ch, class Tr>
basic_ios<Ch, Tr> &basic_ios<Ch, Tr>::copyfmt(const basic_ios &o)
{
    if (this == &o)
        return *this;
    __call(erase_event);
    __copy(o);
    __t = o.__t;
    __f = o.__f;
    __call(copyfmt_event);
    exceptions(o.__ex);
    return *this;
}
template <class Ch, class Tr> locale basic_ios<Ch, Tr>::imbue(const locale &l)
{
    const locale old = ios_base::imbue(l);
    if (rdbuf())
        rdbuf()->pubimbue(l);
    return old;
}
template <class Ch, class Tr>
char basic_ios<Ch, Tr>::narrow(Ch c, char other) const
{
    if (__loc.__is_classic() && c >= 0 && c <= 127)
        return static_cast<char>(c);
    return use_facet<ctype<Ch>>(__loc).narrow(c, other);
}
template <class Ch, class Tr> Ch basic_ios<Ch, Tr>::widen(char c) const
{
    if (__loc.__is_classic())
        return static_cast<Ch>(static_cast<unsigned char>(c));
    return use_facet<ctype<Ch>>(__loc).widen(c);
}
template <class Ch, class Tr> void basic_ios<Ch, Tr>::move(basic_ios &o)
{
    __copy(o);
    __st = o.__st;
    __ex = o.__ex;
    __t = o.__t;
    __f = o.__f;
    __buf = nullptr;
    o.__t = nullptr;
}
template <class Ch, class Tr>
void basic_ios<Ch, Tr>::swap(basic_ios &o) noexcept
{
    ios_base::__swap(o);
    __v1::swap(__t, o.__t);
    __v1::swap(__f, o.__f);
}
template class basic_ios<char>;
template class basic_ios<wchar_t>;

// ---- basic_streambuf ----

template <class Ch, class Tr>
basic_streambuf<Ch, Tr>::basic_streambuf() = default;
template <class Ch, class Tr>
basic_streambuf<Ch, Tr>::basic_streambuf(const basic_streambuf &) = default;
template <class Ch, class Tr>
basic_streambuf<Ch, Tr> &
basic_streambuf<Ch, Tr>::operator=(const basic_streambuf &) = default;
template <class Ch, class Tr>
basic_streambuf<Ch, Tr>::~basic_streambuf() = default;
template <class Ch, class Tr>
void basic_streambuf<Ch, Tr>::swap(basic_streambuf &o)
{
    __v1::swap(__eb, o.__eb);
    __v1::swap(__g, o.__g);
    __v1::swap(__eg, o.__eg);
    __v1::swap(__pb, o.__pb);
    __v1::swap(__p, o.__p);
    __v1::swap(__ep, o.__ep);
    const locale l = __l;
    __l = o.__l;
    o.__l = l;
}
template <class Ch, class Tr>
locale basic_streambuf<Ch, Tr>::pubimbue(const locale &l)
{
    const locale old = __l;
    imbue(l);
    __l = l;
    return old;
}
template <class Ch, class Tr>
void basic_streambuf<Ch, Tr>::imbue(const locale &)
{
}
template <class Ch, class Tr>
basic_streambuf<Ch, Tr> *basic_streambuf<Ch, Tr>::setbuf(Ch *, streamsize)
{
    return this;
}
template <class Ch, class Tr>
typename Tr::pos_type basic_streambuf<Ch, Tr>::seekoff(off_type, __seekdir,
                                                       __openmode)
{
    return pos_type(off_type(-1));
}
template <class Ch, class Tr>
typename Tr::pos_type basic_streambuf<Ch, Tr>::seekpos(pos_type, __openmode)
{
    return pos_type(off_type(-1));
}
template <class Ch, class Tr> int basic_streambuf<Ch, Tr>::sync()
{
    return 0;
}
template <class Ch, class Tr> streamsize basic_streambuf<Ch, Tr>::showmanyc()
{
    return 0;
}
template <class Ch, class Tr>
streamsize basic_streambuf<Ch, Tr>::xsgetn(Ch *to, streamsize n)
{
    streamsize done = 0;
    while (done < n) {
        if (const streamsize there = __eg - __g) {
            const streamsize k = n - done < there ? n - done : there;
            Tr::copy(to + done, __g, static_cast<size_t>(k));
            __g += k;
            done += k;
            continue;
        }
        const int_type c = uflow();
        if (Tr::eq_int_type(c, Tr::eof()))
            break;
        to[done++] = Tr::to_char_type(c);
    }
    return done;
}
template <class Ch, class Tr>
typename Tr::int_type basic_streambuf<Ch, Tr>::underflow()
{
    return Tr::eof();
}
template <class Ch, class Tr>
typename Tr::int_type basic_streambuf<Ch, Tr>::uflow()
{
    const int_type c = underflow();
    return Tr::eq_int_type(c, Tr::eof()) ? c : Tr::to_int_type(*__g++);
}
template <class Ch, class Tr>
typename Tr::int_type basic_streambuf<Ch, Tr>::pbackfail(int_type)
{
    return Tr::eof();
}
template <class Ch, class Tr>
streamsize basic_streambuf<Ch, Tr>::xsputn(const Ch *s, streamsize n)
{
    streamsize done = 0;
    while (done < n) {
        if (const streamsize room = __ep - __p) {
            const streamsize k = n - done < room ? n - done : room;
            Tr::copy(__p, s + done, static_cast<size_t>(k));
            __p += k;
            done += k;
            continue;
        }
        if (Tr::eq_int_type(overflow(Tr::to_int_type(s[done])), Tr::eof()))
            break;
        ++done;
    }
    return done;
}
template <class Ch, class Tr>
typename Tr::int_type basic_streambuf<Ch, Tr>::overflow(int_type)
{
    return Tr::eof();
}
template class basic_streambuf<char>;
template class basic_streambuf<wchar_t>;

} // namespace __v1
} // namespace std

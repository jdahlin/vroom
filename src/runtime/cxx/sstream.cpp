// The streams of <sstream>.
#include <sstream>

namespace std
{
inline namespace __v1
{

template <class Ch, class Tr, class Al>
basic_stringbuf<Ch, Tr, Al>::basic_stringbuf(__openmode m) : __m(m)
{
    __start();
}
template <class Ch, class Tr, class Al>
basic_stringbuf<Ch, Tr, Al>::basic_stringbuf(const _String &s, __openmode m)
    : __s(s), __m(m)
{
    __start();
}
template <class Ch, class Tr, class Al>
basic_stringbuf<Ch, Tr, Al>::~basic_stringbuf() = default;

// [stringbuf.cons]/4: the areas of a string that was just set
template <class Ch, class Tr, class Al>
void basic_stringbuf<Ch, Tr, Al>::__start()
{
    const size_t n = __s.size();
    if (__m & __mode_out)
        __s.resize(__s.capacity());
    Ch *const p = __s.data();
    __high = p + n;
    if (__m & __mode_in)
        this->setg(p, p, __high);
    else
        this->setg(p, __high, __high);
    if (__m & __mode_out) {
        this->setp(p, p + __s.size());
        if (__m & (__mode_ate | __mode_app))
            this->__put_at(__high);
    } else {
        this->setp(nullptr, nullptr);
    }
}
template <class Ch, class Tr, class Al>
Ch *basic_stringbuf<Ch, Tr, Al>::__end() const
{
    if (this->pptr() > __high)
        __high = this->pptr();
    return __high;
}
template <class Ch, class Tr, class Al>
basic_string<Ch, Tr, Al> basic_stringbuf<Ch, Tr, Al>::str() const
{
    return _String(__s.data(), static_cast<size_t>(__end() - __s.data()));
}
template <class Ch, class Tr, class Al>
void basic_stringbuf<Ch, Tr, Al>::str(const _String &s)
{
    __s = s;
    __start();
}

// the places of the pointers in the string, which is another after a move
template <class Ch, class Tr, class Al>
struct basic_stringbuf<Ch, Tr, Al>::__places {
    ptrdiff_t get, get_end, put, high;
};
template <class Ch, class Tr, class Al>
typename basic_stringbuf<Ch, Tr, Al>::__places
basic_stringbuf<Ch, Tr, Al>::__save() const
{
    const Ch *const p = __s.data();
    return {this->gptr() - p, this->egptr() - p,
            this->pptr() ? this->pptr() - p : -1, __end() - p};
}
template <class Ch, class Tr, class Al>
void basic_stringbuf<Ch, Tr, Al>::__restore(const __places &x)
{
    Ch *const p = __s.data();
    this->setg(p, p + x.get, p + x.get_end);
    if (x.put >= 0) {
        this->setp(p, p + __s.size());
        this->__put_at(p + x.put);
    } else {
        this->setp(nullptr, nullptr);
    }
    __high = p + x.high;
}
template <class Ch, class Tr, class Al>
basic_stringbuf<Ch, Tr, Al>::basic_stringbuf(basic_stringbuf &&o)
    : basic_streambuf<Ch, Tr>(o), __m(o.__m)
{
    const __places x = o.__save();
    __s = static_cast<_String &&>(o.__s);
    __restore(x);
    o.__s.clear();
    o.__start();
}
template <class Ch, class Tr, class Al>
basic_stringbuf<Ch, Tr, Al> &
basic_stringbuf<Ch, Tr, Al>::operator=(basic_stringbuf &&o)
{
    basic_stringbuf t(static_cast<basic_stringbuf &&>(o));
    swap(t);
    return *this;
}
template <class Ch, class Tr, class Al>
void basic_stringbuf<Ch, Tr, Al>::swap(basic_stringbuf &o)
{
    const __places x = __save(), y = o.__save();
    basic_streambuf<Ch, Tr>::swap(o); // (the locales)
    __s.swap(o.__s);
    __v1::swap(__m, o.__m);
    __restore(y);
    o.__restore(x);
}

// [stringbuf.virtuals]
template <class Ch, class Tr, class Al>
typename Tr::int_type basic_stringbuf<Ch, Tr, Al>::underflow()
{
    if (!(__m & __mode_in) || this->gptr() == __end())
        return Tr::eof();
    this->setg(this->eback(), this->gptr(), __high);
    return Tr::to_int_type(*this->gptr());
}
template <class Ch, class Tr, class Al>
typename Tr::int_type basic_stringbuf<Ch, Tr, Al>::pbackfail(int_type c)
{
    if (this->gptr() == this->eback())
        return Tr::eof();
    if (Tr::eq_int_type(c, Tr::eof())) {
        this->gbump(-1);
        return Tr::not_eof(c);
    }
    if (!Tr::eq(Tr::to_char_type(c), this->gptr()[-1])) {
        if (!(__m & __mode_out))
            return Tr::eof();
        this->gptr()[-1] = Tr::to_char_type(c);
    }
    this->gbump(-1);
    return c;
}
template <class Ch, class Tr, class Al>
typename Tr::int_type basic_stringbuf<Ch, Tr, Al>::overflow(int_type c)
{
    if (!(__m & __mode_out))
        return Tr::eof();
    if (Tr::eq_int_type(c, Tr::eof()))
        return Tr::not_eof(c);
    if (this->pptr() == this->epptr()) {
        const __places x = __save();
        __s.resize(__s.size() < 32 ? 64 : __s.size() * 2);
        __s.resize(__s.capacity());
        __restore(x);
    }
    *this->pptr() = Tr::to_char_type(c);
    this->pbump(1);
    return c;
}
template <class Ch, class Tr, class Al>
streamsize basic_stringbuf<Ch, Tr, Al>::xsputn(const Ch *s, streamsize n)
{
    if (!(__m & __mode_out))
        return 0;
    if (this->epptr() - this->pptr() < n) {
        const __places x = __save();
        const size_t need = static_cast<size_t>(x.put + n);
        __s.resize(need < 2 * __s.size() ? 2 * __s.size() : need);
        __s.resize(__s.capacity());
        __restore(x);
    }
    Tr::copy(this->pptr(), s, static_cast<size_t>(n));
    this->__put_at(this->pptr() + n);
    return n;
}
template <class Ch, class Tr, class Al>
typename Tr::pos_type
basic_stringbuf<Ch, Tr, Al>::seekoff(off_type n, __seekdir d, __openmode m)
{
    const pos_type none = pos_type(off_type(-1));
    m &= __m;
    if (!(m & (__mode_in | __mode_out)) ||
        ((m & __mode_in) && (m & __mode_out) && d == __seek_cur))
        return none;
    Ch *const p = __s.data();
    Ch *const end = __end();
    off_type from = 0;
    if (d == __seek_cur)
        from = (m & __mode_in ? this->gptr() : this->pptr()) - p;
    else if (d == __seek_end)
        from = end - p;
    if (n < -from || n > end - p - from)
        return none;
    from += n;
    if (m & __mode_in)
        this->setg(p, p + from, end);
    if (m & __mode_out)
        this->__put_at(p + from);
    return pos_type(from);
}
template <class Ch, class Tr, class Al>
typename Tr::pos_type basic_stringbuf<Ch, Tr, Al>::seekpos(pos_type p,
                                                           __openmode m)
{
    return seekoff(off_type(p), __seek_beg, m);
}
template class basic_stringbuf<char>;
template class basic_stringbuf<wchar_t>;

#define STREAM(Name, Base, more, mode)                                         \
    template <class Ch, class Tr, class Al>                                    \
    Name<Ch, Tr, Al>::Name() : Base<Ch, Tr>(&__b), __b(mode)                   \
    {                                                                          \
    }                                                                          \
    template <class Ch, class Tr, class Al>                                    \
    Name<Ch, Tr, Al>::Name(__openmode m) : Base<Ch, Tr>(&__b), __b(m | (more)) \
    {                                                                          \
    }                                                                          \
    template <class Ch, class Tr, class Al>                                    \
    Name<Ch, Tr, Al>::Name(const _String &s, __openmode m)                     \
        : Base<Ch, Tr>(&__b), __b(s, m | (more))                               \
    {                                                                          \
    }                                                                          \
    template <class Ch, class Tr, class Al>                                    \
    Name<Ch, Tr, Al>::Name(Name &&o)                                           \
        : Base<Ch, Tr>(static_cast<Base<Ch, Tr> &&>(o)),                       \
          __b(static_cast<basic_stringbuf<Ch, Tr, Al> &&>(o.__b))              \
    {                                                                          \
        this->set_rdbuf(&__b);                                                 \
    }                                                                          \
    template <class Ch, class Tr, class Al>                                    \
    Name<Ch, Tr, Al> &Name<Ch, Tr, Al>::operator=(Name &&o)                    \
    {                                                                          \
        Base<Ch, Tr>::operator=(static_cast<Base<Ch, Tr> &&>(o));              \
        __b = static_cast<basic_stringbuf<Ch, Tr, Al> &&>(o.__b);              \
        return *this;                                                          \
    }                                                                          \
    template <class Ch, class Tr, class Al>                                    \
    Name<Ch, Tr, Al>::~Name() = default;                                       \
    template <class Ch, class Tr, class Al>                                    \
    void Name<Ch, Tr, Al>::swap(Name &o)                                       \
    {                                                                          \
        Base<Ch, Tr>::swap(o);                                                 \
        __b.swap(o.__b);                                                       \
    }                                                                          \
    template class Name<char>;                                                 \
    template class Name<wchar_t>;
STREAM(basic_istringstream, basic_istream, __mode_in, __mode_in)
STREAM(basic_ostringstream, basic_ostream, __mode_out, __mode_out)
STREAM(basic_stringstream, basic_iostream, __openmode(), __mode_in | __mode_out)

} // namespace __v1
} // namespace std

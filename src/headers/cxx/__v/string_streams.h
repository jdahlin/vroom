// The members of <sstream>'s classes, for an allocator, traits or a character of a program's own: libv++.a has those of
// char and wchar_t.
#pragma once
#include <sstream>

namespace std
{
inline namespace __v1
{

template <class _Ch, class _Tr, class _Al>
basic_stringbuf<_Ch, _Tr, _Al>::basic_stringbuf(__openmode __how) : __m(__how)
{
    __start();
}
template <class _Ch, class _Tr, class _Al>
basic_stringbuf<_Ch, _Tr, _Al>::basic_stringbuf(const _String &__str,
                                                __openmode __how)
    : __s(__str), __m(__how)
{
    __start();
}
#if __cplusplus >= 202002L
template <class _Ch, class _Tr, class _Al>
basic_stringbuf<_Ch, _Tr, _Al>::basic_stringbuf(__openmode __how,
                                                const _Al &__a)
    : __s(__a), __m(__how)
{
    __start();
}
template <class _Ch, class _Tr, class _Al>
basic_stringbuf<_Ch, _Tr, _Al>::basic_stringbuf(basic_stringbuf &&__o,
                                                const _Al &__a)
    : basic_streambuf<_Ch, _Tr>(__o), __s(__a), __m(__o.__m)
{
    const __places __x = __o.__save();
    __s = _String(static_cast<_String &&>(__o.__s), __a);
    __restore(__x);
    __o.__s.clear();
    __o.__start();
}
#endif
template <class _Ch, class _Tr, class _Al>
basic_stringbuf<_Ch, _Tr, _Al>::~basic_stringbuf() = default;

// [stringbuf.cons]/4: the areas of a string that was just set
template <class _Ch, class _Tr, class _Al>
void basic_stringbuf<_Ch, _Tr, _Al>::__start()
{
    const size_t __n = __s.size();
    if (__m & __mode_out)
        __s.resize(__s.capacity());
    _Ch *const __p = __s.data();
    __high = __p + __n;
    if (__m & __mode_in)
        this->setg(__p, __p, __high);
    else
        this->setg(__p, __high, __high);
    if (__m & __mode_out) {
        this->setp(__p, __p + __s.size());
        if (__m & (__mode_ate | __mode_app))
            this->__put_at(__high);
    } else {
        this->setp(nullptr, nullptr);
    }
}
template <class _Ch, class _Tr, class _Al>
_Ch *basic_stringbuf<_Ch, _Tr, _Al>::__end() const
{
    if (this->pptr() > __high)
        __high = this->pptr();
    return __high;
}
template <class _Ch, class _Tr, class _Al>
basic_string<_Ch, _Tr, _Al> basic_stringbuf<_Ch, _Tr, _Al>::str() const &
{
    return _String(__s.data(), static_cast<size_t>(__end() - __s.data()),
                   __s.get_allocator());
}
template <class _Ch, class _Tr, class _Al>
void basic_stringbuf<_Ch, _Tr, _Al>::str(const _String &__str)
{
    __s = __str;
    __start();
}

// the places of the pointers in the string, which is another after a move
template <class _Ch, class _Tr, class _Al>
struct basic_stringbuf<_Ch, _Tr, _Al>::__places {
    ptrdiff_t __get, __get_end, __put, __high;
};
template <class _Ch, class _Tr, class _Al>
typename basic_stringbuf<_Ch, _Tr, _Al>::__places
basic_stringbuf<_Ch, _Tr, _Al>::__save() const
{
    const _Ch *const __p = __s.data();
    return {this->gptr() - __p, this->egptr() - __p,
            this->pptr() ? this->pptr() - __p : -1, __end() - __p};
}
template <class _Ch, class _Tr, class _Al>
void basic_stringbuf<_Ch, _Tr, _Al>::__restore(const __places &__x)
{
    _Ch *const __p = __s.data();
    this->setg(__p, __p + __x.__get, __p + __x.__get_end);
    if (__x.__put >= 0) {
        this->setp(__p, __p + __s.size());
        this->__put_at(__p + __x.__put);
    } else {
        this->setp(nullptr, nullptr);
    }
    __high = __p + __x.__high;
}
template <class _Ch, class _Tr, class _Al>
basic_stringbuf<_Ch, _Tr, _Al>::basic_stringbuf(basic_stringbuf &&__o)
    : basic_streambuf<_Ch, _Tr>(__o), __m(__o.__m)
{
    const __places __x = __o.__save();
    __s = static_cast<_String &&>(__o.__s);
    __restore(__x);
    __o.__s.clear();
    __o.__start();
}
template <class _Ch, class _Tr, class _Al>
basic_stringbuf<_Ch, _Tr, _Al> &
basic_stringbuf<_Ch, _Tr, _Al>::operator=(basic_stringbuf &&__o)
{
    basic_stringbuf __t(static_cast<basic_stringbuf &&>(__o));
    swap(__t);
    return *this;
}
template <class _Ch, class _Tr, class _Al>
void basic_stringbuf<_Ch, _Tr, _Al>::swap(basic_stringbuf &__o)
#if __cplusplus >= 202002L
    noexcept(allocator_traits<_Al>::propagate_on_container_swap::value ||
             allocator_traits<_Al>::is_always_equal::value)
#endif
{
    const __places __x = __save(), __y = __o.__save();
    basic_streambuf<_Ch, _Tr>::swap(__o); // (the locales)
    __s.swap(__o.__s);
    __v1::swap(__m, __o.__m);
    __restore(__y);
    __o.__restore(__x);
}

// [stringbuf.virtuals]
template <class _Ch, class _Tr, class _Al>
typename _Tr::int_type basic_stringbuf<_Ch, _Tr, _Al>::underflow()
{
    if (!(__m & __mode_in) || this->gptr() == __end())
        return _Tr::eof();
    this->setg(this->eback(), this->gptr(), __high);
    return _Tr::to_int_type(*this->gptr());
}
template <class _Ch, class _Tr, class _Al>
typename _Tr::int_type basic_stringbuf<_Ch, _Tr, _Al>::pbackfail(int_type __c)
{
    if (this->gptr() == this->eback())
        return _Tr::eof();
    if (_Tr::eq_int_type(__c, _Tr::eof())) {
        this->gbump(-1);
        return _Tr::not_eof(__c);
    }
    if (!_Tr::eq(_Tr::to_char_type(__c), this->gptr()[-1])) {
        if (!(__m & __mode_out))
            return _Tr::eof();
        this->gptr()[-1] = _Tr::to_char_type(__c);
    }
    this->gbump(-1);
    return __c;
}
template <class _Ch, class _Tr, class _Al>
typename _Tr::int_type basic_stringbuf<_Ch, _Tr, _Al>::overflow(int_type __c)
{
    if (!(__m & __mode_out))
        return _Tr::eof();
    if (_Tr::eq_int_type(__c, _Tr::eof()))
        return _Tr::not_eof(__c);
    if (this->pptr() == this->epptr()) {
        const __places __x = __save();
        __s.resize(__s.size() < 32 ? 64 : __s.size() * 2);
        __s.resize(__s.capacity());
        __restore(__x);
    }
    *this->pptr() = _Tr::to_char_type(__c);
    this->pbump(1);
    return __c;
}
template <class _Ch, class _Tr, class _Al>
streamsize basic_stringbuf<_Ch, _Tr, _Al>::xsputn(const _Ch *__str,
                                                  streamsize __n)
{
    if (!(__m & __mode_out))
        return 0;
    if (this->epptr() - this->pptr() < __n) {
        const __places __x = __save();
        const size_t __need = static_cast<size_t>(__x.__put + __n);
        __s.resize(__need < 2 * __s.size() ? 2 * __s.size() : __need);
        __s.resize(__s.capacity());
        __restore(__x);
    }
    _Tr::copy(this->pptr(), __str, static_cast<size_t>(__n));
    this->__put_at(this->pptr() + __n);
    return __n;
}
template <class _Ch, class _Tr, class _Al>
typename _Tr::pos_type basic_stringbuf<_Ch, _Tr, _Al>::seekoff(off_type __n,
                                                               __seekdir __d,
                                                               __openmode __how)
{
    const pos_type __none = pos_type(off_type(-1));
    __how &= __mode_in | __mode_out;
    if (!__how || (__how & ~__m) ||
        ((__how & __mode_in) && (__how & __mode_out) && __d == __seek_cur))
        return __none;
    _Ch *const __p = __s.data();
    _Ch *const __e = __end();
    off_type __from = 0;
    if (__d == __seek_cur)
        __from = (__how & __mode_in ? this->gptr() : this->pptr()) - __p;
    else if (__d == __seek_end)
        __from = __e - __p;
    if (__n < -__from || __n > __e - __p - __from)
        return __none;
    __from += __n;
    if (__how & __mode_in)
        this->setg(__p, __p + __from, __e);
    if (__how & __mode_out)
        this->__put_at(__p + __from);
    return pos_type(__from);
}
template <class _Ch, class _Tr, class _Al>
typename _Tr::pos_type basic_stringbuf<_Ch, _Tr, _Al>::seekpos(pos_type __p,
                                                               __openmode __how)
{
    return seekoff(off_type(__p), __seek_beg, __how);
}
extern template class basic_stringbuf<char>;
extern template class basic_stringbuf<wchar_t>;

#define _VXX_MEMBERS(__name, _Base, __more, __mode)                            \
    template <class _Ch, class _Tr, class _Al>                                 \
    __name<_Ch, _Tr, _Al>::__name()                                            \
        : _Base<_Ch, _Tr>(__builtin_addressof(__b)), __b(__mode)               \
    {                                                                          \
    }                                                                          \
    template <class _Ch, class _Tr, class _Al>                                 \
    __name<_Ch, _Tr, _Al>::__name(__openmode __how)                            \
        : _Base<_Ch, _Tr>(__builtin_addressof(__b)), __b(__how | (__more))     \
    {                                                                          \
    }                                                                          \
    template <class _Ch, class _Tr, class _Al>                                 \
    __name<_Ch, _Tr, _Al>::__name(const _String &__str, __openmode __how)      \
        : _Base<_Ch, _Tr>(__builtin_addressof(__b)),                           \
          __b(__str, __how | (__more))                                         \
    {                                                                          \
    }                                                                          \
    template <class _Ch, class _Tr, class _Al>                                 \
    __name<_Ch, _Tr, _Al>::__name(__name &&__o)                                \
        : _Base<_Ch, _Tr>(static_cast<_Base<_Ch, _Tr> &&>(__o)),               \
          __b(static_cast<basic_stringbuf<_Ch, _Tr, _Al> &&>(__o.__b))         \
    {                                                                          \
        this->set_rdbuf(__builtin_addressof(__b));                             \
    }                                                                          \
    template <class _Ch, class _Tr, class _Al>                                 \
    __name<_Ch, _Tr, _Al> &__name<_Ch, _Tr, _Al>::operator=(__name &&__o)      \
    {                                                                          \
        _Base<_Ch, _Tr>::operator=(static_cast<_Base<_Ch, _Tr> &&>(__o));      \
        __b = static_cast<basic_stringbuf<_Ch, _Tr, _Al> &&>(__o.__b);         \
        return *this;                                                          \
    }                                                                          \
    template <class _Ch, class _Tr, class _Al>                                 \
    __name<_Ch, _Tr, _Al>::~__name() = default;                                \
    template <class _Ch, class _Tr, class _Al>                                 \
    void __name<_Ch, _Tr, _Al>::swap(__name &__o)                              \
    {                                                                          \
        _Base<_Ch, _Tr>::swap(__o);                                            \
        __b.swap(__o.__b);                                                     \
    }                                                                          \
    extern template class __name<char>;                                        \
    extern template class __name<wchar_t>;
_VXX_MEMBERS(basic_istringstream, basic_istream, __mode_in, __mode_in)
_VXX_MEMBERS(basic_ostringstream, basic_ostream, __mode_out, __mode_out)
_VXX_MEMBERS(basic_stringstream, basic_iostream, __openmode(),
             __mode_in | __mode_out)
#undef _VXX_MEMBERS

} // namespace __v1
} // namespace std

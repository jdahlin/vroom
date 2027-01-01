// The facets of numbers, times, money and messages [locale.categories], for a program that asks for one or has its own.
//
// The streams format by themselves, and call a facet only where a locale has one that is not the standard's.  So the
// standard's are in no locale: use_facet makes them (__standard).  What they do is in libv++.a, by way of a stream
// buffer on the iterators.
#pragma once
#include <ios>
#include <iterator>
#include <time.h>

namespace std
{
inline namespace __v1
{

// a buffer that reads from two iterators, a character at a time
template <class _Ch, class _It> class __reads_from : public basic_streambuf<_Ch>
{
    using _Tr = char_traits<_Ch>;
    _It &__i;
    const _It &__e;
    typename _Tr::int_type underflow() override
    {
        return __i == __e ? _Tr::eof() : _Tr::to_int_type(*__i);
    }
    typename _Tr::int_type uflow() override
    {
        const typename _Tr::int_type __c = underflow();
        if (!_Tr::eq_int_type(__c, _Tr::eof()))
            ++__i;
        return __c;
    }

  public:
    __reads_from(_It &__x, const _It &__y) : __i(__x), __e(__y)
    {
    }
};
// ... and one that writes to an iterator
template <class _Ch, class _It> class __writes_to : public basic_streambuf<_Ch>
{
    using _Tr = char_traits<_Ch>;
    _It &__i;
    typename _Tr::int_type overflow(typename _Tr::int_type __c) override
    {
        *__i = _Tr::to_char_type(__c);
        ++__i;
        return __c;
    }

  public:
    explicit __writes_to(_It &__x) : __i(__x)
    {
    }
};

// [locale.num.get], [locale.nm.put]
#define _VXX_READS(_)                                                          \
    _(bool)                                                                    \
    _(long)                                                                    \
    _(long long)                                                               \
    _(unsigned short)                                                          \
    _(unsigned int)                                                            \
    _(unsigned long)                                                           \
    _(unsigned long long)                                                      \
    _(float)                                                                   \
    _(double)                                                                  \
    _(long double)                                                             \
    _(void *)
#define _VXX_WRITES(_)                                                         \
    _(bool)                                                                    \
    _(long)                                                                    \
    _(long long)                                                               \
    _(unsigned long)                                                           \
    _(unsigned long long)                                                      \
    _(double)                                                                  \
    _(long double)                                                             \
    _(const void *)
template <class _Ch, class _Tp>
void __read_number(basic_streambuf<_Ch> &, ios_base &, __iostate &, _Tp &);
template <class _Ch, class _Tp>
void __write_number(basic_streambuf<_Ch> &, ios_base &, _Ch, _Tp);

template <class _Ch, class _It = istreambuf_iterator<_Ch>>
class num_get : public locale::facet
{
  public:
    using char_type = _Ch;
    using iter_type = _It;
    using __standard = num_get;
    static locale::id id;
    explicit num_get(size_t __n = 0) : facet(__n)
    {
    }
#define _VXX_GET(_Tp)                                                          \
    _It get(_It __b, _It __e, ios_base &__i, __iostate &__s, _Tp &__v) const   \
    {                                                                          \
        return do_get(__b, __e, __i, __s, __v);                                \
    }
    _VXX_READS(_VXX_GET)
#undef _VXX_GET

  protected:
    ~num_get() override = default;
#define _VXX_GET(_Tp)                                                          \
    virtual _It do_get(_It __b, _It __e, ios_base &__i, __iostate &__s,        \
                       _Tp &__v) const                                         \
    {                                                                          \
        __reads_from<_Ch, _It> __r(__b, __e);                                  \
        __v1::__read_number<_Ch>(__r, __i, __s, __v);                          \
        return __b;                                                            \
    }
    _VXX_READS(_VXX_GET)
#undef _VXX_GET
};
template <class _Ch, class _It> locale::id num_get<_Ch, _It>::id;

template <class _Ch, class _It = ostreambuf_iterator<_Ch>>
class num_put : public locale::facet
{
  public:
    using char_type = _Ch;
    using iter_type = _It;
    using __standard = num_put;
    static locale::id id;
    explicit num_put(size_t __n = 0) : facet(__n)
    {
    }
#define _VXX_PUT(_Tp)                                                          \
    _It put(_It __o, ios_base &__i, _Ch __fill, _Tp __v) const                 \
    {                                                                          \
        return do_put(__o, __i, __fill, __v);                                  \
    }
    _VXX_WRITES(_VXX_PUT)
#undef _VXX_PUT

  protected:
    ~num_put() override = default;
#define _VXX_PUT(_Tp)                                                          \
    virtual _It do_put(_It __o, ios_base &__i, _Ch __fill, _Tp __v) const      \
    {                                                                          \
        __writes_to<_Ch, _It> __w(__o);                                        \
        __v1::__write_number<_Ch>(__w, __i, __fill, __v);                      \
        return __o;                                                            \
    }
    _VXX_WRITES(_VXX_PUT)
#undef _VXX_PUT
};
template <class _Ch, class _It> locale::id num_put<_Ch, _It>::id;
#undef _VXX_READS
#undef _VXX_WRITES

// [category.time]
class time_base
{
  public:
    enum dateorder { no_order, dmy, mdy, ymd, ydm };
};
// (the conversions of a format, or with no end the one that is there)
template <class _Ch>
void __read_time(basic_streambuf<_Ch> &, const locale &, __iostate &, ::tm *,
                 const _Ch *, const _Ch *);
template <class _Ch>
void __write_time(basic_streambuf<_Ch> &, const ::tm *, char __format,
                  char __modifier, void *__names = nullptr);

template <class _Ch, class _It = istreambuf_iterator<_Ch>>
class time_get : public locale::facet, public time_base
{
    static _It __read(_It __b, _It __e, ios_base &__i, __iostate &__s,
                      ::tm *__t, const char *__f)
    {
        _Ch __w[8];
        size_t __n = 0;
        for (; __f[__n]; ++__n)
            __w[__n] = static_cast<_Ch>(__f[__n]);
        __reads_from<_Ch, _It> __r(__b, __e);
        __v1::__read_time<_Ch>(__r, __i.getloc(), __s, __t, __w, __w + __n);
        return __b;
    }

  public:
    using char_type = _Ch;
    using iter_type = _It;
    using __standard = time_get;
    static locale::id id;
    explicit time_get(size_t __n = 0) : facet(__n)
    {
    }
    dateorder date_order() const
    {
        return do_date_order();
    }
#define _VXX_GET(__name)                                                       \
    _It get_##__name(_It __b, _It __e, ios_base &__i, __iostate &__s,          \
                     ::tm *__t) const                                          \
    {                                                                          \
        return do_get_##__name(__b, __e, __i, __s, __t);                       \
    }
    _VXX_GET(time)
    _VXX_GET(date)
    _VXX_GET(weekday)
    _VXX_GET(monthname)
    _VXX_GET(year)
#undef _VXX_GET
    _It get(_It __b, _It __e, ios_base &__i, __iostate &__s, ::tm *__t,
            char __format, char __modifier = 0) const
    {
        return do_get(__b, __e, __i, __s, __t, __format, __modifier);
    }
    _It get(_It __b, _It __e, ios_base &__i, __iostate &__s, ::tm *__t,
            const _Ch *__f, const _Ch *__fe) const
    {
        __s = ios_base::goodbit;
        __reads_from<_Ch, _It> __r(__b, __e);
        while (__f != __fe && __s == ios_base::goodbit) {
            // (each conversion by do_get, which may be a program's own)
            if (*__f == _Ch('%') && __fe - __f > 1) {
                char __c = static_cast<char>(*++__f), __m = 0;
                if ((__c == 'E' || __c == 'O') && __fe - __f > 1) {
                    __m = __c;
                    __c = static_cast<char>(*++__f);
                }
                ++__f;
                __b = do_get(__b, __e, __i, __s, __t, __c, __m);
            } else {
                __v1::__read_time<_Ch>(__r, __i.getloc(), __s, __t, __f,
                                       __f + 1);
                ++__f;
            }
        }
        if (__f != __fe)
            __s |= ios_base::failbit;
        return __b;
    }

  protected:
    ~time_get() override = default;
    virtual dateorder do_date_order() const
    {
        return mdy;
    }
#define _VXX_GET(__name, __format)                                             \
    virtual _It do_get_##__name(_It __b, _It __e, ios_base &__i,               \
                                __iostate &__s, ::tm *__t) const               \
    {                                                                          \
        return __read(__b, __e, __i, __s, __t, __format);                      \
    }
    _VXX_GET(time, "%H:%M:%S")
    _VXX_GET(date, "%m/%d/%y")
    _VXX_GET(weekday, "%a")
    _VXX_GET(monthname, "%b")
    _VXX_GET(year, "%Y")
#undef _VXX_GET
    virtual _It do_get(_It __b, _It __e, ios_base &__i, __iostate &__s,
                       ::tm *__t, char __format, char) const
    {
        const char __f[] = {'%', __format, 0};
        __s = ios_base::goodbit;
        return __read(__b, __e, __i, __s, __t, __f);
    }
};
template <class _Ch, class _It> locale::id time_get<_Ch, _It>::id;

template <class _Ch, class _It = ostreambuf_iterator<_Ch>>
class time_put : public locale::facet
{
  public:
    using char_type = _Ch;
    using iter_type = _It;
    using __standard = time_put;
    static locale::id id;
    explicit time_put(size_t __n = 0) : facet(__n)
    {
    }
    _It put(_It __o, ios_base &__i, _Ch __fill, const ::tm *__t, const _Ch *__f,
            const _Ch *__fe) const
    {
        for (; __f != __fe; ++__f) {
            if (*__f != _Ch('%') || __fe - __f < 2) {
                *__o = *__f;
                ++__o;
                continue;
            }
            char __c = static_cast<char>(*++__f), __m = 0;
            if ((__c == 'E' || __c == 'O') && __fe - __f > 1) {
                __m = __c;
                __c = static_cast<char>(*++__f);
            }
            __o = do_put(__o, __i, __fill, __t, __c, __m);
        }
        return __o;
    }
    _It put(_It __o, ios_base &__i, _Ch __fill, const ::tm *__t, char __format,
            char __modifier = 0) const
    {
        return do_put(__o, __i, __fill, __t, __format, __modifier);
    }

  protected:
    ~time_put() override = default;
    virtual _It do_put(_It __o, ios_base &, _Ch, const ::tm *__t, char __format,
                       char __modifier) const
    {
        __writes_to<_Ch, _It> __w(__o);
        __v1::__write_time<_Ch>(__w, __t, __format, __modifier);
        return __o;
    }
};
template <class _Ch, class _It> locale::id time_put<_Ch, _It>::id;

// [category.monetary]
class money_base
{
  public:
    enum part { none, space, symbol, sign, value };
    struct pattern {
        char field[4];
    };
};
template <class _Ch, bool __international = false>
class moneypunct : public locale::facet, public money_base
{
  public:
    using char_type = _Ch;
    using string_type = basic_string<_Ch>;
    using __standard = moneypunct;
    static constexpr bool intl = __international;
    static locale::id id;
    explicit moneypunct(size_t __n = 0) : facet(__n)
    {
    }
#define _VXX_MEMBERS(_)                                                        \
    _(_Ch, decimal_point, _Ch('.'))                                            \
    _(_Ch, thousands_sep, _Ch(','))                                            \
    _(string, grouping, string())                                              \
    _(string_type, curr_symbol, string_type())                                 \
    _(string_type, positive_sign, string_type())                               \
    _(string_type, negative_sign, string_type(1, _Ch('-')))                    \
    _(int, frac_digits, 0)                                                     \
    _(pattern, pos_format, (pattern{{symbol, sign, none, value}}))             \
    _(pattern, neg_format, (pattern{{symbol, sign, none, value}}))
#define _VXX_ONE(_Tp, __name, __v)                                             \
    _Tp __name() const                                                         \
    {                                                                          \
        return do_##__name();                                                  \
    }
    _VXX_MEMBERS(_VXX_ONE)
#undef _VXX_ONE

  protected:
    ~moneypunct() override = default;
#define _VXX_ONE(_Tp, __name, __v)                                             \
    virtual _Tp do_##__name() const                                            \
    {                                                                          \
        return __v;                                                            \
    }
    _VXX_MEMBERS(_VXX_ONE)
#undef _VXX_ONE
#undef _VXX_MEMBERS
};
template <class _Ch, bool __international>
locale::id moneypunct<_Ch, __international>::id;

// (of digits, with a - in front of a negative amount)
template <class _Ch>
void __read_money(basic_streambuf<_Ch> &, bool __international, ios_base &,
                  __iostate &, string &);
template <class _Ch>
void __write_money(basic_streambuf<_Ch> &, bool __international, ios_base &,
                   _Ch, const string &);
string __money_digits(long double);
long double __money_amount(const string &);

template <class _Ch, class _It = istreambuf_iterator<_Ch>>
class money_get : public locale::facet
{
  public:
    using char_type = _Ch;
    using iter_type = _It;
    using string_type = basic_string<_Ch>;
    using __standard = money_get;
    static locale::id id;
    explicit money_get(size_t __n = 0) : facet(__n)
    {
    }
    _It get(_It __b, _It __e, bool __intl, ios_base &__i, __iostate &__s,
            long double &__v) const
    {
        return do_get(__b, __e, __intl, __i, __s, __v);
    }
    _It get(_It __b, _It __e, bool __intl, ios_base &__i, __iostate &__s,
            string_type &__v) const
    {
        return do_get(__b, __e, __intl, __i, __s, __v);
    }

  protected:
    ~money_get() override = default;
    virtual _It do_get(_It __b, _It __e, bool __intl, ios_base &__i,
                       __iostate &__s, long double &__v) const
    {
        __reads_from<_Ch, _It> __r(__b, __e);
        string __d;
        __v1::__read_money<_Ch>(__r, __intl, __i, __s, __d);
        if (!(__s & ios_base::failbit))
            __v = __v1::__money_amount(__d);
        return __b;
    }
    virtual _It do_get(_It __b, _It __e, bool __intl, ios_base &__i,
                       __iostate &__s, string_type &__v) const
    {
        __reads_from<_Ch, _It> __r(__b, __e);
        string __d;
        __v1::__read_money<_Ch>(__r, __intl, __i, __s, __d);
        if (!(__s & ios_base::failbit))
            __v.assign(__d.begin(), __d.end());
        return __b;
    }
};
template <class _Ch, class _It> locale::id money_get<_Ch, _It>::id;

template <class _Ch, class _It = ostreambuf_iterator<_Ch>>
class money_put : public locale::facet
{
  public:
    using char_type = _Ch;
    using iter_type = _It;
    using string_type = basic_string<_Ch>;
    using __standard = money_put;
    static locale::id id;
    explicit money_put(size_t __n = 0) : facet(__n)
    {
    }
    _It put(_It __o, bool __intl, ios_base &__i, _Ch __fill,
            long double __v) const
    {
        return do_put(__o, __intl, __i, __fill, __v);
    }
    _It put(_It __o, bool __intl, ios_base &__i, _Ch __fill,
            const string_type &__v) const
    {
        return do_put(__o, __intl, __i, __fill, __v);
    }

  protected:
    ~money_put() override = default;
    virtual _It do_put(_It __o, bool __intl, ios_base &__i, _Ch __fill,
                       long double __v) const
    {
        __writes_to<_Ch, _It> __w(__o);
        __v1::__write_money<_Ch>(__w, __intl, __i, __fill,
                                 __v1::__money_digits(__v));
        return __o;
    }
    virtual _It do_put(_It __o, bool __intl, ios_base &__i, _Ch __fill,
                       const string_type &__v) const
    {
        __writes_to<_Ch, _It> __w(__o);
        string __d;
        for (const _Ch __c : __v)
            __d += static_cast<char>(__c);
        __v1::__write_money<_Ch>(__w, __intl, __i, __fill, __d);
        return __o;
    }
};
template <class _Ch, class _It> locale::id money_put<_Ch, _It>::id;

// [category.messages]: catgets', whose text is UTF-8
class messages_base
{
  public:
    using catalog = int;
};
int __open_messages(const string &);
string __get_message(int, int, int, const char *);
void __close_messages(int);
template <class _Ch> class messages : public locale::facet, public messages_base
{
  public:
    using char_type = _Ch;
    using string_type = basic_string<_Ch>;
    using __standard = messages;
    static locale::id id;
    explicit messages(size_t __n = 0) : facet(__n)
    {
    }
    catalog open(const string &__s, const locale &__l) const
    {
        return do_open(__s, __l);
    }
    string_type get(catalog __c, int __set, int __id,
                    const string_type &__other) const
    {
        return do_get(__c, __set, __id, __other);
    }
    void close(catalog __c) const
    {
        do_close(__c);
    }

  protected:
    ~messages() override = default;
    virtual catalog do_open(const string &__s, const locale &) const
    {
        return __v1::__open_messages(__s);
    }
    virtual string_type do_get(catalog __c, int __set, int __id,
                               const string_type &__other) const
    {
        const string __m = __v1::__get_message(__c, __set, __id, "");
        return __m.empty() ? __other : string_type(__m.begin(), __m.end());
    }
    virtual void do_close(catalog __c) const
    {
        __v1::__close_messages(__c);
    }
};
template <class _Ch> locale::id messages<_Ch>::id;

// The facets of a named locale.  Those of numbers are the system's; the others are the same in all
template <class _Ch> class numpunct_byname : public numpunct<_Ch>
{
    _Ch __point, __sep;
    string __groups;

  public:
    explicit numpunct_byname(const char *__s, size_t __n = 0)
        : numpunct<_Ch>(__n)
    {
        const locale __l(__s);
        const numpunct<_Ch> &__f = __v1::use_facet<numpunct<_Ch>>(__l);
        __point = __f.decimal_point();
        __sep = __f.thousands_sep();
        __groups = __f.grouping();
    }
    explicit numpunct_byname(const string &__s, size_t __n = 0)
        : numpunct_byname(__s.c_str(), __n)
    {
    }

  protected:
    ~numpunct_byname() override = default;
    _Ch do_decimal_point() const override
    {
        return __point;
    }
    _Ch do_thousands_sep() const override
    {
        return __sep;
    }
    string do_grouping() const override
    {
        return __groups;
    }
};
// (a name that is none is an error)
#define _VXX_BYNAME(__name, ...)                                               \
    class __name##_byname : public __VA_ARGS__                                 \
    {                                                                          \
      public:                                                                  \
        explicit __name##_byname(const char *__s, size_t __n = 0)              \
            : __VA_ARGS__(__n)                                                 \
        {                                                                      \
            static_cast<void>(locale(__s));                                    \
        }                                                                      \
        explicit __name##_byname(const string &__s, size_t __n = 0)            \
            : __name##_byname(__s.c_str(), __n)                                \
        {                                                                      \
        }                                                                      \
                                                                               \
      protected:                                                               \
        ~__name##_byname() override = default;                                 \
    };
template <class _Ch>
_VXX_BYNAME(collate, collate<_Ch>)
template <class _Ch>
_VXX_BYNAME(messages, messages<_Ch>)
template <class _In, class _Ex, class _State>
_VXX_BYNAME(codecvt, codecvt<_In, _Ex, _State>)
template <class _Ch, class _It = istreambuf_iterator<_Ch>>
_VXX_BYNAME(time_get, time_get<_Ch, _It>)
template <class _Ch, class _It = ostreambuf_iterator<_Ch>>
_VXX_BYNAME(time_put, time_put<_Ch, _It>)
template <class _Ch, bool __international = false>
_VXX_BYNAME(moneypunct, moneypunct<_Ch, __international>)
#undef _VXX_BYNAME
template <class _Ch>
class ctype_byname;
template <> class ctype_byname<char> : public ctype<char>
{
  public:
    explicit ctype_byname(const char *__s, size_t __n = 0)
        : ctype(nullptr, false, __n)
    {
        static_cast<void>(locale(__s));
    }
    explicit ctype_byname(const string &__s, size_t __n = 0)
        : ctype_byname(__s.c_str(), __n)
    {
    }

  protected:
    ~ctype_byname() override = default;
};
template <> class ctype_byname<wchar_t> : public ctype<wchar_t>
{
  public:
    explicit ctype_byname(const char *__s, size_t __n = 0) : ctype(__n)
    {
        static_cast<void>(locale(__s));
    }
    explicit ctype_byname(const string &__s, size_t __n = 0)
        : ctype_byname(__s.c_str(), __n)
    {
    }

  protected:
    ~ctype_byname() override = default;
};

} // namespace __v1
} // namespace std

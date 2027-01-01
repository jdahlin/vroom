// char_traits [char.traits] and <string_view> [string.view.synop], and the hash of bytes.
//
// Not here yet: construction from a range (C++23).
#pragma once
#include <__v/iterator.h>
#if __cplusplus >= 202002L
#include <__v/compare.h>
#endif

namespace std
{
inline namespace __v1
{

using streamoff = long long;
using streamsize = ptrdiff_t;
template <class _State> class fpos
{
    streamoff __offset = 0;
    _State __st = {};

  public:
    constexpr fpos() = default;
    constexpr fpos(streamoff __o) : __offset(__o)
    {
    }
    constexpr operator streamoff() const
    {
        return __offset;
    }
    constexpr _State state() const
    {
        return __st;
    }
    constexpr void state(_State __s)
    {
        __st = __s;
    }
    constexpr fpos &operator+=(streamoff __o)
    {
        __offset += __o;
        return *this;
    }
    constexpr fpos &operator-=(streamoff __o)
    {
        __offset -= __o;
        return *this;
    }
    constexpr fpos operator+(streamoff __o) const
    {
        fpos __r = *this;
        return __r += __o;
    }
    constexpr fpos operator-(streamoff __o) const
    {
        fpos __r = *this;
        return __r -= __o;
    }
};
// (mbstate_t is libc's, whose header the core does not read: this is as large and as zero)
struct __multibyte_state {
    int __count = 0;
    unsigned __bytes = 0;
};
using streampos = fpos<__multibyte_state>;
using wstreampos = streampos;
using u16streampos = streampos;
using u32streampos = streampos;

// the traits of a character, whose bytes compare as it does when _Byte says so
template <class _Ch, class _Int, _Int __eof, bool __byte> struct __char_traits {
    using char_type = _Ch;
    using int_type = _Int;
    using off_type = streamoff;
    using pos_type = streampos;
    using state_type = __multibyte_state;
#if __cplusplus >= 202002L
    using comparison_category = strong_ordering;
#endif
    static _VXX_CONSTEXPR20 _Ch *assign(_Ch *__to, size_t __n, _Ch __c)
    {
        if constexpr (__byte)
            if (!__builtin_is_constant_evaluated()) {
                __builtin_memset(__to, static_cast<unsigned char>(__c), __n);
                return __to;
            }
        for (size_t __i = 0; __i != __n; ++__i)
            __to[__i] = __c;
        return __to;
    }
    static constexpr void assign(_Ch &__to, const _Ch &__c) noexcept
    {
        __to = __c;
    }
    static constexpr bool eq(_Ch __a, _Ch __b) noexcept
    {
        return __a == __b;
    }
    static constexpr bool lt(_Ch __a, _Ch __b) noexcept
    {
        if constexpr (__byte) // ([char.traits.specializations.char]/6)
            return static_cast<unsigned char>(__a) <
                   static_cast<unsigned char>(__b);
        else
            return __a < __b;
    }
    static constexpr int compare(const _Ch *__a, const _Ch *__b, size_t __n)
    {
        if constexpr (__byte)
            return __n ? __builtin_memcmp(__a, __b, __n) : 0;
        for (size_t __i = 0; __i != __n; ++__i)
            if (!(__a[__i] == __b[__i]))
                return lt(__a[__i], __b[__i]) ? -1 : 1;
        return 0;
    }
    static constexpr size_t length(const _Ch *__s)
    {
        if constexpr (__is_same(_Ch, char))
            return __builtin_strlen(__s);
        size_t __n = 0;
        while (!(__s[__n] == _Ch()))
            ++__n;
        return __n;
    }
    static constexpr const _Ch *find(const _Ch *__s, size_t __n, const _Ch &__c)
    {
        if constexpr (__is_same(_Ch, char))
            return __n ? __builtin_char_memchr(
                             __s, static_cast<unsigned char>(__c), __n)
                       : nullptr;
        for (size_t __i = 0; __i != __n; ++__i)
            if (__s[__i] == __c)
                return __s + __i;
        return nullptr;
    }
    static _VXX_CONSTEXPR20 _Ch *move(_Ch *__to, const _Ch *__from, size_t __n)
    {
        if (__n)
            __builtin_memmove(__to, __from, __n * sizeof(_Ch));
        return __to;
    }
    static _VXX_CONSTEXPR20 _Ch *copy(_Ch *__to, const _Ch *__from, size_t __n)
    {
        if (__n)
            __builtin_memcpy(__to, __from, __n * sizeof(_Ch));
        return __to;
    }
    static constexpr _Int not_eof(_Int __c) noexcept
    {
        return __c == __eof ? _Int(0) : __c;
    }
    static constexpr _Ch to_char_type(_Int __c) noexcept
    {
        return static_cast<_Ch>(__c);
    }
    static constexpr _Int to_int_type(_Ch __c) noexcept
    {
        if constexpr (__byte)
            return static_cast<unsigned char>(__c);
        else
            return static_cast<_Int>(__c);
    }
    static constexpr bool eq_int_type(_Int __a, _Int __b) noexcept
    {
        return __a == __b;
    }
    static constexpr _Int eof() noexcept
    {
        return __eof;
    }
};
template <class _Ch> struct char_traits;
template <> struct char_traits<char> : __char_traits<char, int, -1, true> {};
template <>
struct char_traits<wchar_t>
    : __char_traits<wchar_t, __WINT_TYPE__, static_cast<__WINT_TYPE__>(-1),
                    false> {};
template <>
struct char_traits<char16_t>
    : __char_traits<char16_t, __UINT_LEAST16_TYPE__,
                    static_cast<__UINT_LEAST16_TYPE__>(-1), false> {};
template <>
struct char_traits<char32_t>
    : __char_traits<char32_t, __UINT_LEAST32_TYPE__,
                    static_cast<__UINT_LEAST32_TYPE__>(-1), false> {};
#if __cplusplus >= 202002L
template <>
struct char_traits<char8_t>
    : __char_traits<char8_t, unsigned, static_cast<unsigned>(-1), true> {};
#endif

// the searches of string_view and string [string.find].  They answer npos, or a place
template <class _Ch, class _Tr>
constexpr size_t __find_text(const _Ch *__s, size_t __n, const _Ch *__what,
                             size_t __k, size_t __from) noexcept
{
    if (__from > __n || __n - __from < __k)
        return static_cast<size_t>(-1);
    if (!__k)
        return __from;
    const _Ch *__at = __s + __from, *const __end = __s + __n - __k + 1;
    while (__at != __end) {
        __at = _Tr::find(__at, static_cast<size_t>(__end - __at), *__what);
        if (!__at)
            break;
        if (_Tr::compare(__at, __what, __k) == 0)
            return static_cast<size_t>(__at - __s);
        ++__at;
    }
    return static_cast<size_t>(-1);
}
template <class _Ch, class _Tr>
constexpr size_t __rfind_text(const _Ch *__s, size_t __n, const _Ch *__what,
                              size_t __k, size_t __from) noexcept
{
    if (__n < __k)
        return static_cast<size_t>(-1);
    for (size_t __i = (__n - __k < __from ? __n - __k : __from) + 1; __i--;)
        if (_Tr::compare(__s + __i, __what, __k) == 0)
            return __i;
    return static_cast<size_t>(-1);
}
// the first, or the last, that is one of a set (__in) or none of it
template <class _Ch, class _Tr>
constexpr size_t __find_set(const _Ch *__s, size_t __n, const _Ch *__set,
                            size_t __k, size_t __from, bool __in) noexcept
{
    for (size_t __i = __from; __i < __n; ++__i)
        if ((_Tr::find(__set, __k, __s[__i]) != nullptr) == __in)
            return __i;
    return static_cast<size_t>(-1);
}
template <class _Ch, class _Tr>
constexpr size_t __rfind_set(const _Ch *__s, size_t __n, const _Ch *__set,
                             size_t __k, size_t __from, bool __in) noexcept
{
    for (size_t __i = __from < __n ? __from + 1 : __n; __i--;)
        if ((_Tr::find(__set, __k, __s[__i]) != nullptr) == __in)
            return __i;
    return static_cast<size_t>(-1);
}
template <class _Ch, class _Tr>
constexpr int __compare_text(const _Ch *__a, size_t __n, const _Ch *__b,
                             size_t __k) noexcept
{
    const int __c = _Tr::compare(__a, __b, __n < __k ? __n : __k);
    return __c ? __c : __n < __k ? -1 : __n > __k;
}

// [string.view.template]
template <class _Ch, class _Tr = char_traits<_Ch>> class basic_string_view
{
    const _Ch *__p = nullptr;
    size_t __n = 0;

  public:
    using traits_type = _Tr;
    using value_type = _Ch;
    using pointer = _Ch *;
    using const_pointer = const _Ch *;
    using reference = _Ch &;
    using const_reference = const _Ch &;
    using const_iterator = const _Ch *;
    using iterator = const _Ch *;
    using const_reverse_iterator = __v1::reverse_iterator<const _Ch *>;
    using reverse_iterator = const_reverse_iterator;
    using size_type = size_t;
    using difference_type = ptrdiff_t;
    static constexpr size_t npos = static_cast<size_t>(-1);

    constexpr basic_string_view() noexcept = default;
    constexpr basic_string_view(const basic_string_view &) noexcept = default;
    constexpr basic_string_view &
    operator=(const basic_string_view &) noexcept = default;
    constexpr basic_string_view(const _Ch *__s)
        : __p(__s), __n(_Tr::length(__s))
    {
    }
#if __cplusplus > 202002L
    basic_string_view(nullptr_t) = delete;
#endif
    constexpr basic_string_view(const _Ch *__s, size_t __k) : __p(__s), __n(__k)
    {
    }
#if __cplusplus >= 202002L
    template <
        class _It, class _End,
        enable_if_t<__is_same(_It, _Ch *) || __is_same(_It, const _Ch *), int> =
            0,
        enable_if_t<__is_same(_End, _Ch *) || __is_same(_End, const _Ch *),
                    int> = 0>
    constexpr basic_string_view(_It __f, _End __l)
        : __p(__f), __n(static_cast<size_t>(__l - __f))
    {
    }
#endif

    constexpr const _Ch *begin() const noexcept
    {
        return __p;
    }
    constexpr const _Ch *end() const noexcept
    {
        return __p + __n;
    }
    constexpr const _Ch *cbegin() const noexcept
    {
        return __p;
    }
    constexpr const _Ch *cend() const noexcept
    {
        return __p + __n;
    }
    constexpr const_reverse_iterator rbegin() const noexcept
    {
        return const_reverse_iterator(__p + __n);
    }
    constexpr const_reverse_iterator rend() const noexcept
    {
        return const_reverse_iterator(__p);
    }
    constexpr const_reverse_iterator crbegin() const noexcept
    {
        return const_reverse_iterator(__p + __n);
    }
    constexpr const_reverse_iterator crend() const noexcept
    {
        return const_reverse_iterator(__p);
    }
    constexpr size_t size() const noexcept
    {
        return __n;
    }
    constexpr size_t length() const noexcept
    {
        return __n;
    }
    constexpr size_t max_size() const noexcept
    {
        return static_cast<size_t>(-1) / 2 / sizeof(_Ch);
    }
    [[nodiscard]] constexpr bool empty() const noexcept
    {
        return !__n;
    }
    constexpr const _Ch &operator[](size_t __i) const noexcept
    {
        return __p[__i];
    }
    constexpr const _Ch &at(size_t __i) const
    {
        if (__i >= __n)
            __v1::__throw_out_of_range("string_view::at");
        return __p[__i];
    }
    constexpr const _Ch &front() const noexcept
    {
        return *__p;
    }
    constexpr const _Ch &back() const noexcept
    {
        return __p[__n - 1];
    }
    constexpr const _Ch *data() const noexcept
    {
        return __p;
    }
    constexpr void remove_prefix(size_t __k) noexcept
    {
        __p += __k;
        __n -= __k;
    }
    constexpr void remove_suffix(size_t __k) noexcept
    {
        __n -= __k;
    }
    constexpr void swap(basic_string_view &__o) noexcept
    {
        const basic_string_view __old = *this;
        *this = __o;
        __o = __old;
    }
    _VXX_CONSTEXPR20 size_t copy(_Ch *__to, size_t __k, size_t __from = 0) const
    {
        const basic_string_view __part = substr(__from, __k);
        _Tr::copy(__to, __part.__p, __part.__n);
        return __part.__n;
    }
    constexpr basic_string_view substr(size_t __from = 0,
                                       size_t __k = npos) const
    {
        if (__from > __n)
            __v1::__throw_out_of_range("string_view::substr");
        return basic_string_view(__p + __from,
                                 __n - __from < __k ? __n - __from : __k);
    }
    constexpr int compare(basic_string_view __o) const noexcept
    {
        return __v1::__compare_text<_Ch, _Tr>(__p, __n, __o.__p, __o.__n);
    }
    constexpr int compare(size_t __i, size_t __k, basic_string_view __o) const
    {
        return substr(__i, __k).compare(__o);
    }
    constexpr int compare(size_t __i, size_t __k, basic_string_view __o,
                          size_t __j, size_t __m) const
    {
        return substr(__i, __k).compare(__o.substr(__j, __m));
    }
    constexpr int compare(const _Ch *__s) const
    {
        return compare(basic_string_view(__s));
    }
    constexpr int compare(size_t __i, size_t __k, const _Ch *__s) const
    {
        return substr(__i, __k).compare(basic_string_view(__s));
    }
    constexpr int compare(size_t __i, size_t __k, const _Ch *__s,
                          size_t __m) const
    {
        return substr(__i, __k).compare(basic_string_view(__s, __m));
    }
#if __cplusplus >= 202002L
    constexpr bool starts_with(basic_string_view __o) const noexcept
    {
        return __n >= __o.__n && _Tr::compare(__p, __o.__p, __o.__n) == 0;
    }
    constexpr bool starts_with(_Ch __c) const noexcept
    {
        return __n && _Tr::eq(*__p, __c);
    }
    constexpr bool starts_with(const _Ch *__s) const
    {
        return starts_with(basic_string_view(__s));
    }
    constexpr bool ends_with(basic_string_view __o) const noexcept
    {
        return __n >= __o.__n &&
               _Tr::compare(__p + __n - __o.__n, __o.__p, __o.__n) == 0;
    }
    constexpr bool ends_with(_Ch __c) const noexcept
    {
        return __n && _Tr::eq(__p[__n - 1], __c);
    }
    constexpr bool ends_with(const _Ch *__s) const
    {
        return ends_with(basic_string_view(__s));
    }
#endif
#if __cplusplus > 202002L
    constexpr bool contains(basic_string_view __o) const noexcept
    {
        return find(__o) != npos;
    }
    constexpr bool contains(_Ch __c) const noexcept
    {
        return find(__c) != npos;
    }
    constexpr bool contains(const _Ch *__s) const
    {
        return find(__s) != npos;
    }
#endif

    constexpr size_t find(basic_string_view __o, size_t __i = 0) const noexcept
    {
        return __v1::__find_text<_Ch, _Tr>(__p, __n, __o.__p, __o.__n, __i);
    }
    constexpr size_t find(_Ch __c, size_t __i = 0) const noexcept
    {
        if (__i >= __n)
            return npos;
        const _Ch *__at = _Tr::find(__p + __i, __n - __i, __c);
        return __at ? static_cast<size_t>(__at - __p) : npos;
    }
    constexpr size_t find(const _Ch *__s, size_t __i, size_t __k) const
    {
        return __v1::__find_text<_Ch, _Tr>(__p, __n, __s, __k, __i);
    }
    constexpr size_t find(const _Ch *__s, size_t __i = 0) const
    {
        return find(__s, __i, _Tr::length(__s));
    }
    constexpr size_t rfind(basic_string_view __o,
                           size_t __i = npos) const noexcept
    {
        return __v1::__rfind_text<_Ch, _Tr>(__p, __n, __o.__p, __o.__n, __i);
    }
    constexpr size_t rfind(_Ch __c, size_t __i = npos) const noexcept
    {
        return __v1::__rfind_text<_Ch, _Tr>(__p, __n, &__c, 1, __i);
    }
    constexpr size_t rfind(const _Ch *__s, size_t __i, size_t __k) const
    {
        return __v1::__rfind_text<_Ch, _Tr>(__p, __n, __s, __k, __i);
    }
    constexpr size_t rfind(const _Ch *__s, size_t __i = npos) const
    {
        return rfind(__s, __i, _Tr::length(__s));
    }
#define _VXX_FIND_SET(__name, __function, __in, __start)                       \
    constexpr size_t __name(basic_string_view __o, size_t __i = __start)       \
        const noexcept                                                         \
    {                                                                          \
        return __v1::__function<_Ch, _Tr>(__p, __n, __o.__p, __o.__n, __i,     \
                                          __in);                               \
    }                                                                          \
    constexpr size_t __name(_Ch __c, size_t __i = __start) const noexcept      \
    {                                                                          \
        return __v1::__function<_Ch, _Tr>(__p, __n, &__c, 1, __i, __in);       \
    }                                                                          \
    constexpr size_t __name(const _Ch *__s, size_t __i, size_t __k) const      \
    {                                                                          \
        return __v1::__function<_Ch, _Tr>(__p, __n, __s, __k, __i, __in);      \
    }                                                                          \
    constexpr size_t __name(const _Ch *__s, size_t __i = __start) const        \
    {                                                                          \
        return __v1::__function<_Ch, _Tr>(__p, __n, __s, _Tr::length(__s),     \
                                          __i, __in);                          \
    }
    _VXX_FIND_SET(find_first_of, __find_set, true, 0)
    _VXX_FIND_SET(find_first_not_of, __find_set, false, 0)
    _VXX_FIND_SET(find_last_of, __rfind_set, true, npos)
    _VXX_FIND_SET(find_last_not_of, __rfind_set, false, npos)
#undef _VXX_FIND_SET
};

// [string.view.comparison]: a string and what converts to one.  The second parameter is not deduced
#if __cplusplus >= 202002L
template <class _Tr> struct __traits_order {
    using type = weak_ordering;
};
template <class _Tr>
    requires requires { typename _Tr::comparison_category; }
struct __traits_order<_Tr> {
    using type = typename _Tr::comparison_category;
};
template <class _Ch, class _Tr>
constexpr bool
operator==(basic_string_view<_Ch, _Tr> __x,
           __type_identity_t<basic_string_view<_Ch, _Tr>> __y) noexcept
{
    return __x.size() == __y.size() &&
           _Tr::compare(__x.data(), __y.data(), __x.size()) == 0;
}
template <class _Ch, class _Tr>
constexpr typename __traits_order<_Tr>::type
operator<=>(basic_string_view<_Ch, _Tr> __x,
            __type_identity_t<basic_string_view<_Ch, _Tr>> __y) noexcept
{
    return static_cast<typename __traits_order<_Tr>::type>(__x.compare(__y) <=>
                                                           0);
}
#else
// (the other two differ in a parameter that nobody gives: two views match all three, and the first is taken for the
// most specialized)
#define _VXX_COMPARE(__op)                                                     \
    template <class _Ch, class _Tr>                                            \
    constexpr bool operator __op(basic_string_view<_Ch, _Tr> __x,              \
                                 basic_string_view<_Ch, _Tr> __y) noexcept     \
    {                                                                          \
        return __x.compare(__y) __op 0;                                        \
    }                                                                          \
    template <class _Ch, class _Tr, int = 1>                                   \
    constexpr bool operator __op(                                              \
        basic_string_view<_Ch, _Tr> __x,                                       \
        __type_identity_t<basic_string_view<_Ch, _Tr>> __y) noexcept           \
    {                                                                          \
        return __x.compare(__y) __op 0;                                        \
    }                                                                          \
    template <class _Ch, class _Tr, int = 2>                                   \
    constexpr bool operator __op(                                              \
        __type_identity_t<basic_string_view<_Ch, _Tr>> __x,                    \
        basic_string_view<_Ch, _Tr> __y) noexcept                              \
    {                                                                          \
        return __x.compare(__y) __op 0;                                        \
    }
_VXX_COMPARE(==)
_VXX_COMPARE(!=)
_VXX_COMPARE(<)
_VXX_COMPARE(>)
_VXX_COMPARE(<=)
_VXX_COMPARE(>=)
#undef _VXX_COMPARE
#endif

using string_view = basic_string_view<char>;
using wstring_view = basic_string_view<wchar_t>;
using u16string_view = basic_string_view<char16_t>;
using u32string_view = basic_string_view<char32_t>;
#if __cplusplus >= 202002L
using u8string_view = basic_string_view<char8_t>;
#endif

inline namespace literals
{
inline namespace string_view_literals
{
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wuser-defined-literals"
constexpr string_view operator""sv(const char *__s, size_t __n) noexcept
{
    return string_view(__s, __n);
}
constexpr wstring_view operator""sv(const wchar_t *__s, size_t __n) noexcept
{
    return wstring_view(__s, __n);
}
constexpr u16string_view operator""sv(const char16_t *__s, size_t __n) noexcept
{
    return u16string_view(__s, __n);
}
constexpr u32string_view operator""sv(const char32_t *__s, size_t __n) noexcept
{
    return u32string_view(__s, __n);
}
#if __cplusplus >= 202002L
constexpr u8string_view operator""sv(const char8_t *__s, size_t __n) noexcept
{
    return u8string_view(__s, __n);
}
#endif
#pragma clang diagnostic pop
} // namespace string_view_literals
} // namespace literals

// [unord.hash].  A number is its own hash: the tables mix it
size_t __hash_bytes(const void *, size_t) noexcept;
struct __disabled_hash {
    __disabled_hash() = delete;
    __disabled_hash(const __disabled_hash &) = delete;
    __disabled_hash &operator=(const __disabled_hash &) = delete;
};
template <class _Tp, bool = __is_enum(_Tp)>
struct __enum_hash : __disabled_hash {};
template <class _Tp> struct __enum_hash<_Tp, true> {
    size_t operator()(_Tp __v) const noexcept
    {
        return static_cast<size_t>(__v);
    }
};
template <class _Tp> struct hash : __enum_hash<_Tp> {};
#define _VXX_HASH(__type)                                                      \
    template <> struct hash<__type> {                                          \
        size_t operator()(__type __v) const noexcept                           \
        {                                                                      \
            return static_cast<size_t>(__v);                                   \
        }                                                                      \
    };
_VXX_HASH(bool)
_VXX_HASH(char)
_VXX_HASH(signed char)
_VXX_HASH(unsigned char)
_VXX_HASH(wchar_t)
_VXX_HASH(char16_t)
_VXX_HASH(char32_t)
#if __cplusplus >= 202002L
_VXX_HASH(char8_t)
#endif
_VXX_HASH(short)
_VXX_HASH(unsigned short)
_VXX_HASH(int)
_VXX_HASH(unsigned)
_VXX_HASH(long)
_VXX_HASH(unsigned long)
_VXX_HASH(long long)
_VXX_HASH(unsigned long long)
#undef _VXX_HASH
template <> struct hash<__int128> {
    size_t operator()(__int128 __v) const noexcept
    {
        return static_cast<size_t>(__v ^ (__v >> 64));
    }
};
template <> struct hash<unsigned __int128> {
    size_t operator()(unsigned __int128 __v) const noexcept
    {
        return static_cast<size_t>(__v ^ (__v >> 64));
    }
};
// (both zeros are equal)
template <> struct hash<float> {
    size_t operator()(float __v) const noexcept
    {
        return __v == 0 ? 0 : __builtin_bit_cast(unsigned, __v);
    }
};
template <> struct hash<double> {
    size_t operator()(double __v) const noexcept
    {
        return __v == 0 ? 0 : __builtin_bit_cast(unsigned long long, __v);
    }
};
template <> struct hash<long double> {
    size_t operator()(long double __v) const noexcept
    {
        return hash<double>()(static_cast<double>(__v));
    }
};
template <class _Tp> struct hash<_Tp *> {
    size_t operator()(_Tp *__p) const noexcept
    {
        return reinterpret_cast<size_t>(__p);
    }
};
template <> struct hash<nullptr_t> {
    size_t operator()(nullptr_t) const noexcept
    {
        return 0;
    }
};
template <class _Ch> struct hash<basic_string_view<_Ch, char_traits<_Ch>>> {
    size_t operator()(basic_string_view<_Ch> __s) const noexcept
    {
        return __v1::__hash_bytes(__s.data(), __s.size() * sizeof(_Ch));
    }
};

} // namespace __v1
} // namespace std

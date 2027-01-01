// The class locale [locales]; its facets are in <locale>.
#pragma once
#include <string>

namespace std
{
inline namespace __v1
{

class locale;
template <class _Facet> bool has_facet(const locale &) noexcept;
template <class _Facet> const _Facet &use_facet(const locale &);

class locale
{
  public:
    class facet
    {
        friend class locale;
        size_t __refs; // (of locales, and one more when it is not ours to end)

      protected:
        explicit facet(size_t __n = 0) noexcept : __refs(__n)
        {
        }
        virtual ~facet();

      public:
        facet(const facet &) = delete;
        facet &operator=(const facet &) = delete;
    };
    class id
    {
        friend class locale;
        mutable unsigned __i = 0; // (given when a locale is first asked for it)

      public:
        constexpr id() noexcept = default;
        id(const id &) = delete;
        id &operator=(const id &) = delete;
    };
    using category = int;
    static constexpr category none = 0, collate = 1, ctype = 2, monetary = 4,
                              numeric = 8, time = 16, messages = 32, all = 63;

    locale() noexcept;
    locale(const locale &) noexcept;
    explicit locale(const char *);
    explicit locale(const string &__s) : locale(__s.c_str())
    {
    }
    locale(const locale &, const char *, category);
    locale(const locale &__o, const string &__s, category __c)
        : locale(__o, __s.c_str(), __c)
    {
    }
    template <class _Facet>
    locale(const locale &__o, _Facet *__f) : locale(__o, __f, &_Facet::id)
    {
    }
    locale(const locale &, const locale &, category);
    ~locale();
    const locale &operator=(const locale &) noexcept;
    template <class _Facet> locale combine(const locale &__o) const
    {
        if (!__v1::has_facet<_Facet>(__o))
            __v1::__throw_runtime_error("locale::combine: no such facet");
        const facet &__f = __v1::use_facet<_Facet>(__o);
        return locale(*this, const_cast<facet *>(&__f), &_Facet::id);
    }
    string name() const;
    bool operator==(const locale &) const;
#if __cplusplus < 202002L
    bool operator!=(const locale &__o) const
    {
        return !(*this == __o);
    }
#endif
    template <class _Ch, class _Tr, class _Al>
    bool operator()(const basic_string<_Ch, _Tr, _Al> &__x,
                    const basic_string<_Ch, _Tr, _Al> &__y) const;
    static locale global(const locale &);
    static const locale &classic();

    const facet *__find(const id &) const noexcept;
    bool __is_classic() const noexcept;

  private:
    struct __body;
    __body *__b;
    explicit locale(__body *__x) noexcept : __b(__x)
    {
    }
    locale(const locale &, facet *, const id *);
};
// (one that no locale has unless a program puts it there, <__v/facets.h>)
template <class _Facet, class = void>
inline constexpr bool __is_standard_facet = false;
template <class _Facet>
inline constexpr bool
    __is_standard_facet<_Facet, void_t<typename _Facet::__standard>> =
        __is_same(typename _Facet::__standard, _Facet);
template <class _Facet> const _Facet &__standard_facet()
{
    struct _One : _Facet {
        _One() : _Facet(1)
        {
        }
    };
    static const _Facet *const __f = new _One;
    return *__f;
}
template <class _Facet> bool has_facet(const locale &__l) noexcept
{
    return __is_standard_facet<_Facet> || __l.__find(_Facet::id);
}
[[noreturn]] void __throw_bad_cast();
template <class _Facet> const _Facet &use_facet(const locale &__l)
{
    const locale::facet *__f = __l.__find(_Facet::id);
    if (!__f) {
        if constexpr (__is_standard_facet<_Facet>)
            return __v1::__standard_facet<_Facet>();
        else
            __v1::__throw_bad_cast();
    }
    return static_cast<const _Facet &>(*__f);
}

} // namespace __v1
} // namespace std

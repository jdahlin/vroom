// <variant> [variant.syn].
//
// The alternatives are a union of the first and a union of the others, as far as constant expressions ask for it.  A visit
// is a switch of 16 cases at a time, in one function, where a table would have a function for each alternative.
#pragma once
#include <__v/exception.h>
#include <__v/memory.h>
#include <__v/string_view.h>

namespace std
{
inline namespace __v1
{

inline constexpr size_t variant_npos = static_cast<size_t>(-1);
struct monostate {};
constexpr bool operator==(monostate, monostate) noexcept
{
    return true;
}
#if __cplusplus >= 202002L
constexpr strong_ordering operator<=>(monostate, monostate) noexcept
{
    return strong_ordering::equal;
}
#else
constexpr bool operator!=(monostate, monostate) noexcept
{
    return false;
}
constexpr bool operator<(monostate, monostate) noexcept
{
    return false;
}
constexpr bool operator>(monostate, monostate) noexcept
{
    return false;
}
constexpr bool operator<=(monostate, monostate) noexcept
{
    return true;
}
constexpr bool operator>=(monostate, monostate) noexcept
{
    return true;
}
#endif
template <> struct hash<monostate> {
    size_t operator()(monostate) const noexcept
    {
        return 0x9e3779b9;
    }
};
class bad_variant_access : public exception
{
  public:
    bad_variant_access() noexcept
    {
    }
    bad_variant_access(const bad_variant_access &) noexcept = default;
    bad_variant_access &
    operator=(const bad_variant_access &) noexcept = default;
    ~bad_variant_access() noexcept override;
    const char *what() const noexcept override;
};

template <class... _Tp> class variant;
template <class> struct variant_size;
template <class... _Tp>
struct variant_size<variant<_Tp...>>
    : integral_constant<size_t, sizeof...(_Tp)> {};
template <class _Vp> struct variant_size<const _Vp> : variant_size<_Vp> {};
template <class _Vp> struct variant_size<volatile _Vp> : variant_size<_Vp> {};
template <class _Vp>
struct variant_size<const volatile _Vp> : variant_size<_Vp> {};
template <class _Vp>
inline constexpr size_t variant_size_v = variant_size<_Vp>::value;
template <size_t __i, class> struct variant_alternative;
template <size_t __i, class... _Tp>
struct variant_alternative<__i, variant<_Tp...>> {
    static_assert(__i < sizeof...(_Tp),
                  "no such alternative [variant.helper]/3");
    using type = __type_pack_element<__i, _Tp...>;
};
template <size_t __i, class _Vp>
struct variant_alternative<__i, const _Vp>
    : add_const<typename variant_alternative<__i, _Vp>::type> {};
template <size_t __i, class _Vp>
struct variant_alternative<__i, volatile _Vp>
    : add_volatile<typename variant_alternative<__i, _Vp>::type> {};
template <size_t __i, class _Vp>
struct variant_alternative<__i, const volatile _Vp>
    : add_cv<typename variant_alternative<__i, _Vp>::type> {};
template <size_t __i, class _Vp>
using variant_alternative_t = typename variant_alternative<__i, _Vp>::type;

// the place of T among the types: how many of them it is, and the first
template <class _Tp, class... _Up> constexpr size_t __times_in() noexcept
{
    return (size_t(0) + ... + size_t(__is_same(_Tp, _Up)));
}
template <class _Tp, class... _Up> constexpr size_t __place_in() noexcept
{
    size_t __i = 0;
    (void)((__is_same(_Tp, _Up) || (++__i, false)) || ...);
    return __i;
}

template <bool __trivial, class... _Tp> union __alternatives {};
template <class _Tp, class... _Rest> union __alternatives<true, _Tp, _Rest...> {
    char __none;
    _Tp __head;
    __alternatives<true, _Rest...> __tail;
    constexpr __alternatives() noexcept : __none()
    {
    }
    template <class... _Args>
    constexpr explicit __alternatives(in_place_index_t<0>, _Args &&...__args)
        : __head(static_cast<_Args &&>(__args)...)
    {
    }
    template <size_t __i, class... _Args>
    constexpr explicit __alternatives(in_place_index_t<__i>, _Args &&...__args)
        : __tail(in_place_index<__i - 1>, static_cast<_Args &&>(__args)...)
    {
    }
};
template <class _Tp, class... _Rest>
union __alternatives<false, _Tp, _Rest...> {
    char __none;
    _Tp __head;
    __alternatives<false, _Rest...> __tail;
    constexpr __alternatives() noexcept : __none()
    {
    }
    template <class... _Args>
    constexpr explicit __alternatives(in_place_index_t<0>, _Args &&...__args)
        : __head(static_cast<_Args &&>(__args)...)
    {
    }
    template <size_t __i, class... _Args>
    constexpr explicit __alternatives(in_place_index_t<__i>, _Args &&...__args)
        : __tail(in_place_index<__i - 1>, static_cast<_Args &&>(__args)...)
    {
    }
    _VXX_CONSTEXPR20 ~__alternatives()
    {
    }
};
template <size_t __i, class _Up> constexpr auto &&__alternative(_Up &&__u)
{
    if constexpr (__i == 0)
        return static_cast<_Up &&>(__u).__head;
    else if constexpr (__i == 1)
        return static_cast<_Up &&>(__u).__tail.__head;
    else if constexpr (__i == 2)
        return static_cast<_Up &&>(__u).__tail.__tail.__head;
    else if constexpr (__i == 3)
        return static_cast<_Up &&>(__u).__tail.__tail.__tail.__head;
    else
        return __v1::__alternative<__i - 4>(
            static_cast<_Up &&>(__u).__tail.__tail.__tail.__tail);
}

// calls fn(in_place_index<i>) for a number below n
template <class _Rp, size_t __n, size_t __from = 0, class _Fn>
constexpr _Rp __with_index(size_t __i, _Fn &&__fn)
{
#define _VXX_CASE(__k)                                                         \
    case __from + __k:                                                         \
        if constexpr (__from + __k < __n)                                      \
            return __fn(in_place_index<__from + __k>);                         \
        else                                                                   \
            __builtin_unreachable();
#define _VXX_CASES(__k)                                                        \
    _VXX_CASE(__k) _VXX_CASE(__k + 1) _VXX_CASE(__k + 2) _VXX_CASE(__k + 3)
    if constexpr (__n - __from <= 4) {
        switch (__i) {
            _VXX_CASES(0)
        }
        __builtin_unreachable();
    } else {
        switch (__i) {
            _VXX_CASES(0) _VXX_CASES(4) _VXX_CASES(8) _VXX_CASES(12)
        }
        if constexpr (__from + 16 < __n)
            return __v1::__with_index<_Rp, __n, __from + 16>(__i, __fn);
        else
            __builtin_unreachable();
    }
#undef _VXX_CASES
#undef _VXX_CASE
}

// [variant.ctor]/14: the alternative that an overload set of F(T_i), each for which T_i x[] = {u} is valid, chooses
template <class _Tp> struct __one_element {
    _Tp __x[1];
};
template <size_t __i, class _Tp, class _Up, class = void>
struct __conversion_to {
    void operator()() const;
};
template <size_t __i, class _Tp, class _Up>
struct __conversion_to<__i, _Tp, _Up,
                       void_t<decltype(__one_element<_Tp>{{declval<_Up>()}})>> {
    integral_constant<size_t, __i> operator()(_Tp) const;
};
template <class _Up, class _Seq, class... _Tp> struct __conversions;
template <class _Up, size_t... __i, class... _Tp>
struct __conversions<_Up, integer_sequence<size_t, __i...>, _Tp...>
    : __conversion_to<__i, _Tp, _Up>... {
    using __conversion_to<__i, _Tp, _Up>::operator()...;
};
template <class _Void, class _Up, class... _Tp>
inline constexpr size_t __converts_to = variant_npos;
template <class _Up, class... _Tp>
inline constexpr size_t __converts_to<
    void_t<decltype(__conversions<_Up, make_index_sequence<sizeof...(_Tp)>,
                                  _Tp...>()(declval<_Up>()))>,
    _Up, _Tp...> =
    decltype(__conversions<_Up, make_index_sequence<sizeof...(_Tp)>, _Tp...>()(
        declval<_Up>()))::value;

template <class _Tp> inline constexpr bool __is_in_place = false;
template <> inline constexpr bool __is_in_place<in_place_t> = true;
template <class _Tp>
inline constexpr bool __is_in_place<in_place_type_t<_Tp>> = true;
template <size_t __i>
inline constexpr bool __is_in_place<in_place_index_t<__i>> = true;

struct __variant_access;
template <class... _Tp> class variant
{
    static_assert(sizeof...(_Tp) > 0, "a variant has alternatives");
    static_assert(
        ((__is_object(_Tp) && !__is_array(_Tp)) && ...),
        "an alternative is an object type [variant.variant.general]/3");
    friend struct __variant_access;
    template <class...> friend class variant;
    static constexpr bool
        __ends = (__is_trivially_destructible(_Tp) && ...),
        __copies = (__is_constructible(_Tp, const _Tp &) && ...),
        __moves = (__is_constructible(_Tp, _Tp &&) && ...),
        __copies_simply =
            (__is_trivially_constructible(_Tp, const _Tp &) && ...),
        __moves_simply = (__is_trivially_constructible(_Tp, _Tp &&) && ...),
        __assigns_simply =
            __ends && __copies_simply &&
            (__is_trivially_assignable(_Tp &, const _Tp &) && ...),
        __takes_simply = __ends && __moves_simply &&
                         (__is_trivially_assignable(_Tp &, _Tp &&) && ...);
    using _Index =
        conditional_t<(sizeof...(_Tp) < 255), unsigned char, unsigned short>;
    __alternatives<__ends, _Tp...> __u;
    _Index __at;

    template <size_t __i> using __type = __type_pack_element<__i, _Tp...>;
    template <size_t __i, class... _Args>
    _VXX_CONSTEXPR20 __type<__i> &__make(_Args &&...__args)
    {
        using _Up = decltype(__u);
        ::new (static_cast<void *>(__builtin_addressof(__u)))
            _Up(in_place_index<__i>, static_cast<_Args &&>(__args)...);
        __at = static_cast<_Index>(__i);
        return __v1::__alternative<__i>(__u);
    }
    template <class _Vp> _VXX_CONSTEXPR20 void __make_from(_Vp &&__x)
    {
        if (!__x.valueless_by_exception())
            __v1::__with_index<void, sizeof...(_Tp)>(
                __x.__at, [&]<size_t __i>(in_place_index_t<__i>) {
                    __make<__i>(
                        __v1::__alternative<__i>(static_cast<_Vp &&>(__x).__u));
                });
    }
    _VXX_CONSTEXPR20 void __end() noexcept
    {
        if constexpr (!__ends)
            if (__at != static_cast<_Index>(-1))
                __v1::__with_index<void, sizeof...(_Tp)>(
                    __at, [&]<size_t __i>(in_place_index_t<__i>) {
                        using _Up = __type<__i>;
                        __v1::__alternative<__i>(__u).~_Up();
                    });
        __at = static_cast<_Index>(-1);
    }
    template <class _Vp> _VXX_CONSTEXPR20 void __assign(_Vp &&__x)
    {
        if (__x.valueless_by_exception()) {
            __end();
        } else {
            __v1::__with_index<void, sizeof...(_Tp)>(
                __x.__at, [&]<size_t __i>(in_place_index_t<__i>) {
                    using _Up = __type<__i>;
                    auto &&__from =
                        __v1::__alternative<__i>(static_cast<_Vp &&>(__x).__u);
                    using _From = decltype(__from);
                    if (__at == __i) {
                        __v1::__alternative<__i>(__u) =
                            static_cast<_From>(__from);
                    } else if constexpr (__is_nothrow_constructible(_Up,
                                                                    _From) ||
                                         !__is_nothrow_constructible(_Up,
                                                                     _Up &&)) {
                        __end();
                        __make<__i>(static_cast<_From>(__from));
                    } else {
                        _Up __new(static_cast<_From>(__from));
                        __end();
                        __make<__i>(static_cast<_Up &&>(__new));
                    }
                });
        }
    }

  public:
    template <class _First = __type_pack_element<0, _Tp...>,
              enable_if_t<__is_constructible(_First), int> = 0>
    constexpr variant() noexcept(__is_nothrow_constructible(_First))
        : __u(in_place_index<0>), __at(0)
    {
    }
    constexpr variant(const variant &) __requires(__copies_simply) = default;
    _VXX_CONSTEXPR20 variant(const variant &__x)
        __requires(__copies && !__copies_simply)
        : __u(), __at(static_cast<_Index>(-1))
    {
        __make_from(__x);
    }
    constexpr variant(variant &&) __requires(__moves_simply) = default;
    _VXX_CONSTEXPR20 variant(variant &&__x) noexcept(
        (__is_nothrow_constructible(_Tp, _Tp &&) && ...))
        __requires(__moves && !__moves_simply)
        : __u(), __at(static_cast<_Index>(-1))
    {
        __make_from(static_cast<variant &&>(__x));
    }
    template <class _Up,
              enable_if_t<!__is_same(__remove_cvref(_Up), variant) &&
                              !__is_in_place<__remove_cvref(_Up)>,
                          int> = 0,
              size_t __i = __converts_to<void, _Up, _Tp...>,
              enable_if_t<__i != variant_npos, int> = 0>
    constexpr variant(_Up &&__x) noexcept(
        __is_nothrow_constructible(__type_pack_element<__i, _Tp...>, _Up))
        : __u(in_place_index<__i>, static_cast<_Up &&>(__x)),
          __at(static_cast<_Index>(__i))
    {
    }
    template <size_t __i, class... _Args,
              enable_if_t<(__i < sizeof...(_Tp)), int> = 0,
              enable_if_t<__is_constructible(__type_pack_element<__i, _Tp...>,
                                             _Args...),
                          int> = 0>
    constexpr explicit variant(in_place_index_t<__i>, _Args &&...__args)
        : __u(in_place_index<__i>, static_cast<_Args &&>(__args)...),
          __at(static_cast<_Index>(__i))
    {
    }
    template <size_t __i, class _Up, class... _Args,
              enable_if_t<(__i < sizeof...(_Tp)), int> = 0,
              enable_if_t<__is_constructible(__type_pack_element<__i, _Tp...>,
                                             initializer_list<_Up> &, _Args...),
                          int> = 0>
    constexpr explicit variant(in_place_index_t<__i>, initializer_list<_Up> __l,
                               _Args &&...__args)
        : __u(in_place_index<__i>, __l, static_cast<_Args &&>(__args)...),
          __at(static_cast<_Index>(__i))
    {
    }
    template <class _Up, class... _Args,
              enable_if_t<__times_in<_Up, _Tp...>() == 1 &&
                              __is_constructible(_Up, _Args...),
                          int> = 0>
    constexpr explicit variant(in_place_type_t<_Up>, _Args &&...__args)
        : variant(in_place_index<__place_in<_Up, _Tp...>()>,
                  static_cast<_Args &&>(__args)...)
    {
    }
    template <class _Up, class _Ep, class... _Args,
              enable_if_t<__times_in<_Up, _Tp...>() == 1 &&
                              __is_constructible(_Up, initializer_list<_Ep> &,
                                                 _Args...),
                          int> = 0>
    constexpr explicit variant(in_place_type_t<_Up>, initializer_list<_Ep> __l,
                               _Args &&...__args)
        : variant(in_place_index<__place_in<_Up, _Tp...>()>, __l,
                  static_cast<_Args &&>(__args)...)
    {
    }
    ~variant() __requires(__ends) = default;
    _VXX_CONSTEXPR20 ~variant() __requires(!__ends)
    {
        __end();
    }

    constexpr variant &operator=(const variant &)
        __requires(__assigns_simply) = default;
    _VXX_CONSTEXPR20 variant &operator=(const variant &__x)
        __requires(__copies && !__assigns_simply &&
                   (__is_assignable(_Tp &, const _Tp &) && ...))
    {
        __assign(__x);
        return *this;
    }
    constexpr variant &operator=(variant &&)
        __requires(__takes_simply) = default;
    _VXX_CONSTEXPR20 variant &operator=(variant &&__x) noexcept(
        ((__is_nothrow_constructible(_Tp, _Tp &&) &&
          __is_nothrow_assignable(_Tp &, _Tp &&)) &&
         ...)) __requires(__moves && !__takes_simply &&
                          (__is_assignable(_Tp &, _Tp &&) && ...))
    {
        __assign(static_cast<variant &&>(__x));
        return *this;
    }
    template <class _Up,
              enable_if_t<!__is_same(__remove_cvref(_Up), variant), int> = 0,
              size_t __i = __converts_to<void, _Up, _Tp...>,
              enable_if_t<__i != variant_npos, int> = 0>
    _VXX_CONSTEXPR20 variant &operator=(_Up &&__x)
    {
        using _To = __type<__i>;
        if (__at == __i) {
            __v1::__alternative<__i>(__u) = static_cast<_Up &&>(__x);
        } else if constexpr (__is_nothrow_constructible(_To, _Up) ||
                             !__is_nothrow_constructible(_To, _To &&)) {
            __end();
            __make<__i>(static_cast<_Up &&>(__x));
        } else {
            _To __new(static_cast<_Up &&>(__x));
            __end();
            __make<__i>(static_cast<_To &&>(__new));
        }
        return *this;
    }

    template <size_t __i, class... _Args>
    _VXX_CONSTEXPR20 enable_if_t<
        __is_constructible(__type_pack_element<__i, _Tp...>, _Args...),
        __type_pack_element<__i, _Tp...> &>
    emplace(_Args &&...__args)
    {
        __end();
        return __make<__i>(static_cast<_Args &&>(__args)...);
    }
    template <size_t __i, class _Up, class... _Args>
    _VXX_CONSTEXPR20
        enable_if_t<__is_constructible(__type_pack_element<__i, _Tp...>,
                                       initializer_list<_Up> &, _Args...),
                    __type_pack_element<__i, _Tp...> &>
        emplace(initializer_list<_Up> __l, _Args &&...__args)
    {
        __end();
        return __make<__i>(__l, static_cast<_Args &&>(__args)...);
    }
    template <class _Up, class... _Args>
    _VXX_CONSTEXPR20 enable_if_t<__times_in<_Up, _Tp...>() == 1 &&
                                     __is_constructible(_Up, _Args...),
                                 _Up &>
    emplace(_Args &&...__args)
    {
        return emplace<__place_in<_Up, _Tp...>()>(
            static_cast<_Args &&>(__args)...);
    }
    template <class _Up, class _Ep, class... _Args>
    _VXX_CONSTEXPR20 enable_if_t<
        __times_in<_Up, _Tp...>() == 1 &&
            __is_constructible(_Up, initializer_list<_Ep> &, _Args...),
        _Up &>
    emplace(initializer_list<_Ep> __l, _Args &&...__args)
    {
        return emplace<__place_in<_Up, _Tp...>()>(
            __l, static_cast<_Args &&>(__args)...);
    }
    constexpr bool valueless_by_exception() const noexcept
    {
        return __at == static_cast<_Index>(-1);
    }
    constexpr size_t index() const noexcept
    {
        return valueless_by_exception() ? variant_npos : __at;
    }
    _VXX_CONSTEXPR20 void
    swap(variant &__x) noexcept(((__is_nothrow_constructible(_Tp, _Tp &&) &&
                                  is_nothrow_swappable_v<_Tp>) &&
                                 ...))
    {
        if (__at == __x.__at) {
            if (!valueless_by_exception())
                __v1::__with_index<void, sizeof...(_Tp)>(
                    __at, [&]<size_t __i>(in_place_index_t<__i>) {
                        using __v1::swap;
                        swap(__v1::__alternative<__i>(__u),
                             __v1::__alternative<__i>(__x.__u));
                    });
            return;
        }
        variant __old(static_cast<variant &&>(*this));
        __end();
        __make_from(static_cast<variant &&>(__x));
        __x.__end();
        __x.__make_from(static_cast<variant &&>(__old));
    }
};
template <class... _Tp>
inline constexpr bool __is_relocatable<variant<_Tp...>> =
    (__is_relocatable<_Tp> && ...);

struct __variant_access {
    template <size_t __i, class _Vp>
    static constexpr auto &&__get(_Vp &&__v) noexcept
    {
        return __v1::__alternative<__i>(static_cast<_Vp &&>(__v).__u);
    }
};

// [variant.get]
template <class _Tp, class... _Up>
constexpr bool holds_alternative(const variant<_Up...> &__v) noexcept
{
    static_assert(__times_in<_Tp, _Up...>() == 1,
                  "the type is one alternative [variant.get]/1");
    return __v.index() == __place_in<_Tp, _Up...>();
}
#define _VXX_GET(__const, __ref)                                               \
    template <size_t __i, class... _Tp>                                        \
    constexpr __const __type_pack_element<__i, _Tp...> __ref get(              \
        __const variant<_Tp...> __ref __v)                                     \
    {                                                                          \
        using _Ref = __const __type_pack_element<__i, _Tp...> __ref;           \
        if (__v.index() != __i)                                                \
            __v1::__throw_bad_variant_access();                                \
        return static_cast<_Ref>(__variant_access::__get<__i>(__v));           \
    }                                                                          \
    template <class _Tp, class... _Up>                                         \
    constexpr __const _Tp __ref get(__const variant<_Up...> __ref __v)         \
    {                                                                          \
        static_assert(__times_in<_Tp, _Up...>() == 1,                          \
                      "the type is one alternative [variant.get]/6");          \
        constexpr size_t __i = __place_in<_Tp, _Up...>();                      \
        if (__v.index() != __i)                                                \
            __v1::__throw_bad_variant_access();                                \
        return static_cast<__const _Tp __ref>(                                 \
            __variant_access::__get<__i>(__v));                                \
    }
_VXX_GET(, &)
_VXX_GET(const, &)
_VXX_GET(, &&)
_VXX_GET(const, &&)
#undef _VXX_GET
#define _VXX_GET_IF(__const)                                                   \
    template <size_t __i, class... _Tp>                                        \
    constexpr __const __type_pack_element<__i, _Tp...> *get_if(                \
        __const variant<_Tp...> *__v) noexcept                                 \
    {                                                                          \
        return __v && __v->index() == __i                                      \
                   ? __builtin_addressof(__variant_access::__get<__i>(*__v))   \
                   : nullptr;                                                  \
    }                                                                          \
    template <class _Tp, class... _Up>                                         \
    constexpr __const _Tp *get_if(__const variant<_Up...> *__v) noexcept       \
    {                                                                          \
        static_assert(__times_in<_Tp, _Up...>() == 1,                          \
                      "the type is one alternative [variant.get]/10");         \
        constexpr size_t __i = __place_in<_Tp, _Up...>();                      \
        return __v && __v->index() == __i                                      \
                   ? __builtin_addressof(__variant_access::__get<__i>(*__v))   \
                   : nullptr;                                                  \
    }
_VXX_GET_IF()
_VXX_GET_IF(const)
#undef _VXX_GET_IF

// [variant.relops]
template <class... _Tp>
constexpr bool operator==(const variant<_Tp...> &__x,
                          const variant<_Tp...> &__y)
{
    if (__x.index() != __y.index())
        return false;
    if (__x.valueless_by_exception())
        return true;
    return __v1::__with_index<bool, sizeof...(_Tp)>(
        __x.index(), [&]<size_t __i>(in_place_index_t<__i>) -> bool {
            return static_cast<bool>(__variant_access::__get<__i>(__x) ==
                                     __variant_access::__get<__i>(__y));
        });
}
#if __cplusplus < 202002L
template <class... _Tp>
constexpr bool operator!=(const variant<_Tp...> &__x,
                          const variant<_Tp...> &__y)
{
    return !(__x == __y);
}
#else
template <class... _Tp>
constexpr common_comparison_category_t<__synth_result<_Tp>...>
operator<=>(const variant<_Tp...> &__x, const variant<_Tp...> &__y)
{
    if (__x.valueless_by_exception() || __y.valueless_by_exception())
        return __y.valueless_by_exception() <=> __x.valueless_by_exception();
    if (__x.index() != __y.index())
        return __x.index() <=> __y.index();
    using _Rp = common_comparison_category_t<__synth_result<_Tp>...>;
    return __v1::__with_index<_Rp, sizeof...(_Tp)>(
        __x.index(), [&]<size_t __i>(in_place_index_t<__i>) -> _Rp {
            return __v1::__synth_three_way(__variant_access::__get<__i>(__x),
                                           __variant_access::__get<__i>(__y));
        });
}
#endif
// (the one without a value is before all others)
#define _VXX_COMPARE(__op)                                                     \
    template <class... _Tp>                                                    \
    constexpr bool operator __op(const variant<_Tp...> &__x,                   \
                                 const variant<_Tp...> &__y)                   \
    {                                                                          \
        if (__x.index() != __y.index() || __x.valueless_by_exception())        \
            return __x.index() + 1 __op __y.index() + 1;                       \
        return __v1::__with_index<bool, sizeof...(_Tp)>(                       \
            __x.index(), [&]<size_t __i>(in_place_index_t<__i>) -> bool {      \
                return static_cast<bool>(__variant_access::__get<__i>(         \
                    __x) __op __variant_access::__get<__i>(__y));              \
            });                                                                \
    }
_VXX_COMPARE(<)
_VXX_COMPARE(>)
_VXX_COMPARE(<=)
_VXX_COMPARE(>=)
#undef _VXX_COMPARE

// [variant.visit]: also of what is derived from a variant
template <class... _Tp>
constexpr variant<_Tp...> &__as_variant(variant<_Tp...> &__v) noexcept
{
    return __v;
}
template <class... _Tp>
constexpr const variant<_Tp...> &
__as_variant(const variant<_Tp...> &__v) noexcept
{
    return __v;
}
template <class... _Tp>
constexpr variant<_Tp...> &&__as_variant(variant<_Tp...> &&__v) noexcept
{
    return static_cast<variant<_Tp...> &&>(__v);
}
template <class... _Tp>
constexpr const variant<_Tp...> &&
__as_variant(const variant<_Tp...> &&__v) noexcept
{
    return static_cast<const variant<_Tp...> &&>(__v);
}
template <class _Rp, class _Fn, class _Vp, class... _Rest>
constexpr _Rp __visit(_Fn &&__fn, _Vp &&__v, _Rest &&...__rest)
{
    return __v1::__with_index<_Rp, variant_size<__remove_cvref(_Vp)>::value>(
        __v.index(), [&]<size_t __i>(in_place_index_t<__i>) -> _Rp {
            if constexpr (sizeof...(_Rest) != 0)
                return __v1::__visit<_Rp>(
                    [&](auto &&...__xs) -> _Rp {
                        if constexpr (__is_void(_Rp))
                            __builtin_invoke(
                                static_cast<_Fn &&>(__fn),
                                __variant_access::__get<__i>(
                                    static_cast<_Vp &&>(__v)),
                                static_cast<decltype(__xs)>(__xs)...);
                        else
                            return __builtin_invoke(
                                static_cast<_Fn &&>(__fn),
                                __variant_access::__get<__i>(
                                    static_cast<_Vp &&>(__v)),
                                static_cast<decltype(__xs)>(__xs)...);
                    },
                    static_cast<_Rest &&>(__rest)...);
            else if constexpr (__is_void(_Rp))
                __builtin_invoke(
                    static_cast<_Fn &&>(__fn),
                    __variant_access::__get<__i>(static_cast<_Vp &&>(__v)));
            else
                return __builtin_invoke(
                    static_cast<_Fn &&>(__fn),
                    __variant_access::__get<__i>(static_cast<_Vp &&>(__v)));
        });
}
template <class _Fn, class... _Vp>
constexpr decltype(auto) visit(_Fn &&__fn, _Vp &&...__v)
{
    using _Rp =
        decltype(__builtin_invoke(static_cast<_Fn &&>(__fn),
                                  __variant_access::__get<0>(__v1::__as_variant(
                                      static_cast<_Vp &&>(__v)))...));
    if ((__v1::__as_variant(__v).valueless_by_exception() || ...))
        __v1::__throw_bad_variant_access();
    if constexpr (sizeof...(_Vp) == 0)
        return static_cast<_Fn &&>(__fn)();
    else
        return __v1::__visit<_Rp>(
            static_cast<_Fn &&>(__fn),
            __v1::__as_variant(static_cast<_Vp &&>(__v))...);
}
#if __cplusplus >= 202002L
template <class _Rp, class _Fn, class... _Vp>
constexpr _Rp visit(_Fn &&__fn, _Vp &&...__v)
{
    if ((__v1::__as_variant(__v).valueless_by_exception() || ...))
        __v1::__throw_bad_variant_access();
    if constexpr (sizeof...(_Vp) == 0)
        return static_cast<_Rp>(static_cast<_Fn &&>(__fn)());
    else
        return __v1::__visit<_Rp>(
            static_cast<_Fn &&>(__fn),
            __v1::__as_variant(static_cast<_Vp &&>(__v))...);
}
#endif

template <class... _Tp>
_VXX_CONSTEXPR20 enable_if_t<
    ((__is_constructible(_Tp, _Tp &&) && is_swappable_v<_Tp>) && ...)>
swap(variant<_Tp...> &__x,
     variant<_Tp...> &__y) noexcept(noexcept(__x.swap(__y)))
{
    __x.swap(__y);
}
template <class... _Tp> struct hash<variant<_Tp...>> {
    size_t operator()(const variant<_Tp...> &__v) const
    {
        if (__v.valueless_by_exception())
            return 299792458;
        return __v1::__with_index<size_t, sizeof...(_Tp)>(
                   __v.index(),
                   [&]<size_t __i>(in_place_index_t<__i>) -> size_t {
                       return hash<
                           __remove_const(__type_pack_element<__i, _Tp...>)>()(
                           __variant_access::__get<__i>(__v));
                   }) +
               __v.index();
    }
};

} // namespace __v1
} // namespace std

// The algorithms of std::ranges on memory without objects [specialized.algorithms].
#pragma once
#include <__v/memory.h>
#include <__v/range_access.h>

namespace std
{
inline namespace __v1
{
namespace ranges
{
// [special.mem.concepts]
template <class _It>
concept __nothrow_input =
    input_iterator<_It> && __is_lvalue_reference(iter_reference_t<_It>) &&
    same_as<__remove_cvref(iter_reference_t<_It>), iter_value_t<_It>>;
template <class _Sp, class _It>
concept __nothrow_sentinel = sentinel_for<_Sp, _It>;
template <class _It>
concept __nothrow_forward = __nothrow_input<_It> && forward_iterator<_It> &&
                            __nothrow_sentinel<_It, _It>;
template <class _Rng>
concept __nothrow_input_range =
    range<_Rng> && __nothrow_input<iterator_t<_Rng>> &&
    __nothrow_sentinel<sentinel_t<_Rng>, iterator_t<_Rng>>;
template <class _Rng>
concept __nothrow_forward_range =
    __nothrow_input_range<_Rng> && __nothrow_forward<iterator_t<_Rng>>;

// what is made since, ended when a constructor throws
template <class _It> struct __made_since {
    _It __f;
    _It &__i;
    bool __is_done = false;
    constexpr ~__made_since()
    {
        if (!__is_done)
            for (; __f != __i; ++__f)
                __v1::destroy_at(__builtin_addressof(*__f));
    }
};
template <class _It> constexpr void *__place(_It &__i)
{
    return const_cast<void *>(
        static_cast<const volatile void *>(__builtin_addressof(*__i)));
}

struct __construct_at {
    template <class _Tp, class... _Args>
        requires requires(_Args &&...__args) {
            ::new (static_cast<void *>(nullptr))
                _Tp(static_cast<_Args &&>(__args)...);
        }
    constexpr _Tp *operator()(_Tp *__p, _Args &&...__args) const
    {
        return __v1::construct_at(__p, static_cast<_Args &&>(__args)...);
    }
};
struct __destroy_at {
    template <destructible _Tp>
    constexpr void operator()(_Tp *__p) const noexcept
    {
        __v1::destroy_at(__p);
    }
};
struct __destroy {
    template <__nothrow_input _It, __nothrow_sentinel<_It> _Sp>
        requires destructible<iter_value_t<_It>>
    constexpr _It operator()(_It __f, _Sp __l) const noexcept
    {
        for (; __f != __l; ++__f)
            __v1::destroy_at(__builtin_addressof(*__f));
        return __f;
    }
    template <__nothrow_input_range _Rng>
        requires destructible<range_value_t<_Rng>>
    constexpr borrowed_iterator_t<_Rng> operator()(_Rng &&__r) const noexcept
    {
        return (*this)(ranges::begin(__r), ranges::end(__r));
    }
};
struct __destroy_n {
    template <__nothrow_input _It>
        requires destructible<iter_value_t<_It>>
    constexpr _It operator()(_It __f, iter_difference_t<_It> __n) const noexcept
    {
        for (; __n > 0; (void)--__n, ++__f)
            __v1::destroy_at(__builtin_addressof(*__f));
        return __f;
    }
};

// of no value: f, l; r; and f, n
#define _VXX_MAKE(__name, __needs, __init)                                     \
    struct __##__name {                                                        \
        template <__nothrow_forward _It, __nothrow_sentinel<_It> _Sp>          \
            requires __needs<iter_value_t<_It>>                                \
        _It operator()(_It __f, _Sp __l) const                                 \
        {                                                                      \
            using _Tp = iter_value_t<_It>;                                     \
            __made_since<_It> __guard{__f, __f};                               \
            for (; __f != __l; ++__f)                                          \
                ::new (ranges::__place(__f)) _Tp __init;                       \
            __guard.__is_done = true;                                          \
            return __f;                                                        \
        }                                                                      \
        template <__nothrow_forward_range _Rng>                                \
            requires __needs<range_value_t<_Rng>>                              \
        borrowed_iterator_t<_Rng> operator()(_Rng &&__r) const                 \
        {                                                                      \
            return (*this)(ranges::begin(__r), ranges::end(__r));              \
        }                                                                      \
    };                                                                         \
    struct __##__name##_n {                                                    \
        template <__nothrow_forward _It>                                       \
            requires __needs<iter_value_t<_It>>                                \
        _It operator()(_It __f, iter_difference_t<_It> __n) const              \
        {                                                                      \
            using _Tp = iter_value_t<_It>;                                     \
            __made_since<_It> __guard{__f, __f};                               \
            for (; __n > 0; (void)--__n, ++__f)                                \
                ::new (ranges::__place(__f)) _Tp __init;                       \
            __guard.__is_done = true;                                          \
            return __f;                                                        \
        }                                                                      \
    };                                                                         \
    inline namespace __objects                                                 \
    {                                                                          \
    inline constexpr __##__name __name{};                                      \
    inline constexpr __##__name##_n __name##_n{};                              \
    }
_VXX_MAKE(uninitialized_default_construct, default_initializable, )
_VXX_MAKE(uninitialized_value_construct, default_initializable, ())
#undef _VXX_MAKE

// from another range, which may be longer or shorter
#define _VXX_MAKE(__name, _Ref, __value)                                       \
    struct __##__name {                                                        \
        template <input_iterator _It, sentinel_for<_It> _Sp,                   \
                  __nothrow_forward _Out, __nothrow_sentinel<_Out> _Sp2>       \
            requires constructible_from<iter_value_t<_Out>, _Ref<_It>>         \
        in_out_result<_It, _Out> operator()(_It __f, _Sp __l, _Out __o,        \
                                            _Sp2 __l2) const                   \
        {                                                                      \
            using _Tp = iter_value_t<_Out>;                                    \
            __made_since<_Out> __guard{__o, __o};                              \
            for (; __f != __l && __o != __l2; (void)++__f, ++__o)              \
                ::new (ranges::__place(__o)) _Tp(__value(__f));                \
            __guard.__is_done = true;                                          \
            return {static_cast<_It &&>(__f), __o};                            \
        }                                                                      \
        template <input_range _Rng, __nothrow_forward_range _Rng2>             \
            requires constructible_from<range_value_t<_Rng2>,                  \
                                        _Ref<iterator_t<_Rng>>>                \
        in_out_result<borrowed_iterator_t<_Rng>, borrowed_iterator_t<_Rng2>>   \
        operator()(_Rng &&__r, _Rng2 &&__r2) const                             \
        {                                                                      \
            return (*this)(ranges::begin(__r), ranges::end(__r),               \
                           ranges::begin(__r2), ranges::end(__r2));            \
        }                                                                      \
    };                                                                         \
    struct __##__name##_n {                                                    \
        template <input_iterator _It, __nothrow_forward _Out,                  \
                  __nothrow_sentinel<_Out> _Sp2>                               \
            requires constructible_from<iter_value_t<_Out>, _Ref<_It>>         \
        in_out_result<_It, _Out> operator()(_It __f,                           \
                                            iter_difference_t<_It> __n,        \
                                            _Out __o, _Sp2 __l2) const         \
        {                                                                      \
            using _Tp = iter_value_t<_Out>;                                    \
            __made_since<_Out> __guard{__o, __o};                              \
            for (; __n > 0 && __o != __l2; (void)--__n, (void)++__f, ++__o)    \
                ::new (ranges::__place(__o)) _Tp(__value(__f));                \
            __guard.__is_done = true;                                          \
            return {static_cast<_It &&>(__f), __o};                            \
        }                                                                      \
    };                                                                         \
    inline namespace __objects                                                 \
    {                                                                          \
    inline constexpr __##__name __name{};                                      \
    inline constexpr __##__name##_n __name##_n{};                              \
    }
_VXX_MAKE(uninitialized_copy, iter_reference_t, *)
_VXX_MAKE(uninitialized_move, iter_rvalue_reference_t, ranges::iter_move)
#undef _VXX_MAKE
struct __uninitialized_fill {
    template <__nothrow_forward _It, __nothrow_sentinel<_It> _Sp, class _Tp>
        requires constructible_from<iter_value_t<_It>, const _Tp &>
    _It operator()(_It __f, _Sp __l, const _Tp &__v) const
    {
        __made_since<_It> __guard{__f, __f};
        for (; __f != __l; ++__f)
            ::new (ranges::__place(__f)) iter_value_t<_It>(__v);
        __guard.__is_done = true;
        return __f;
    }
    template <__nothrow_forward_range _Rng, class _Tp>
        requires constructible_from<range_value_t<_Rng>, const _Tp &>
    borrowed_iterator_t<_Rng> operator()(_Rng &&__r, const _Tp &__v) const
    {
        return (*this)(ranges::begin(__r), ranges::end(__r), __v);
    }
};
struct __uninitialized_fill_n {
    template <__nothrow_forward _It, class _Tp>
        requires constructible_from<iter_value_t<_It>, const _Tp &>
    _It operator()(_It __f, iter_difference_t<_It> __n, const _Tp &__v) const
    {
        __made_since<_It> __guard{__f, __f};
        for (; __n > 0; (void)--__n, ++__f)
            ::new (ranges::__place(__f)) iter_value_t<_It>(__v);
        __guard.__is_done = true;
        return __f;
    }
};
inline namespace __objects
{
inline constexpr __construct_at construct_at{};
inline constexpr __destroy_at destroy_at{};
inline constexpr __destroy destroy{};
inline constexpr __destroy_n destroy_n{};
inline constexpr __uninitialized_fill uninitialized_fill{};
inline constexpr __uninitialized_fill_n uninitialized_fill_n{};
} // namespace __objects

} // namespace ranges
} // namespace __v1
} // namespace std

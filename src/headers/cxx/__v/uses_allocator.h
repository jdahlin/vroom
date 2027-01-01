// Uses-allocator construction of pairs too [allocator.uses.construction], for the allocators that hand themselves on.
#pragma once
#include <__v/memory.h>
#include <tuple>

namespace std
{
inline namespace __v1
{

template <class _Tp> struct __pair_maker {
    static constexpr bool __is = false;
};
template <class _Tp, class _Al, class... _Args>
constexpr _Tp __made_with(const _Al &__a, _Args &&...__args);
template <class _T1, class _T2> struct __pair_maker<pair<_T1, _T2>> {
    static constexpr bool __is = true;
    using _Pair = pair<_T1, _T2>;
    template <class _Al> static constexpr _Pair __make(const _Al &__a)
    {
        return _Pair(
            __from_calls(),
            [&]() -> _T1 { return __v1::__made_with<_T1>(__a); },
            [&]() -> _T2 { return __v1::__made_with<_T2>(__a); });
    }
    template <class _Al, class _U1, class _U2>
    static constexpr _Pair __make(const _Al &__a, _U1 &&__x, _U2 &&__y)
    {
        return _Pair(
            __from_calls(),
            [&]() -> _T1 {
                return __v1::__made_with<_T1>(__a, static_cast<_U1 &&>(__x));
            },
            [&]() -> _T2 {
                return __v1::__made_with<_T2>(__a, static_cast<_U2 &&>(__y));
            });
    }
    template <class _Al, class _Up>
    static constexpr _Pair __make(const _Al &__a, _Up &&__p)
    {
        return __make(__a, static_cast<_Up &&>(__p).first,
                      static_cast<_Up &&>(__p).second);
    }
    template <class _Al, class... _A1, class... _A2>
    static constexpr _Pair __make(const _Al &__a, piecewise_construct_t,
                                  tuple<_A1...> __x, tuple<_A2...> __y)
    {
        return _Pair(
            __from_calls(),
            [&]() -> _T1 {
                return __from<_T1>(__a, __x, index_sequence_for<_A1...>());
            },
            [&]() -> _T2 {
                return __from<_T2>(__a, __y, index_sequence_for<_A2...>());
            });
    }
    template <class _Tp, class _Al, class... _Ax, size_t... __i>
    static constexpr _Tp __from(const _Al &__a, tuple<_Ax...> &__x,
                                index_sequence<__i...>)
    {
        return __v1::__made_with<_Tp>(
            __a, static_cast<_Ax &&>(__x.template __at<__i>())...);
    }
};
template <class _Tp, class _Al, class... _Args>
constexpr _Tp __made_with(const _Al &__a, _Args &&...__args)
{
    if constexpr (__pair_maker<__remove_cv(_Tp)>::__is)
        return __pair_maker<__remove_cv(_Tp)>::__make(
            __a, static_cast<_Args &&>(__args)...);
    else
        return __v1::__with_allocator<_Tp>(__a,
                                           static_cast<_Args &&>(__args)...);
}
#if __cplusplus >= 202002L
template <class _Tp, class _Al, class... _Args>
constexpr _Tp make_obj_using_allocator(const _Al &__a, _Args &&...__args)
{
    return __v1::__made_with<_Tp>(__a, static_cast<_Args &&>(__args)...);
}
template <class _Tp, class _Al, class... _Args>
constexpr _Tp *uninitialized_construct_using_allocator(_Tp *__p, const _Al &__a,
                                                       _Args &&...__args)
{
    return ::new (static_cast<void *>(__p))
        _Tp(__v1::__made_with<_Tp>(__a, static_cast<_Args &&>(__args)...));
}
#endif

} // namespace __v1
} // namespace std

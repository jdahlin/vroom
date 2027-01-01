// The comparisons of std::ranges, which <functional> has as well.
#pragma once
#include <__v/concepts.h>

namespace std
{
inline namespace __v1
{
namespace ranges
{
// [range.cmp]
struct equal_to {
    using is_transparent = void;
    template <class _Tp, class _Up>
        requires equality_comparable_with<_Tp, _Up>
    constexpr bool operator()(_Tp &&__t, _Up &&__u) const
        noexcept(noexcept(bool(static_cast<_Tp &&>(__t) ==
                               static_cast<_Up &&>(__u))))
    {
        return static_cast<_Tp &&>(__t) == static_cast<_Up &&>(__u);
    }
};
struct not_equal_to {
    using is_transparent = void;
    template <class _Tp, class _Up>
        requires equality_comparable_with<_Tp, _Up>
    constexpr bool operator()(_Tp &&__t, _Up &&__u) const
    {
        return !(static_cast<_Tp &&>(__t) == static_cast<_Up &&>(__u));
    }
};
#define _VXX_COMPARISON(__name, __e)                                           \
    struct __name {                                                            \
        using is_transparent = void;                                           \
        template <class _Tp, class _Up>                                        \
            requires totally_ordered_with<_Tp, _Up>                            \
        constexpr bool operator()(_Tp &&__t, _Up &&__u) const                  \
        {                                                                      \
            return __e;                                                        \
        }                                                                      \
    };
_VXX_COMPARISON(less, static_cast<_Tp &&>(__t) < static_cast<_Up &&>(__u))
_VXX_COMPARISON(greater, static_cast<_Up &&>(__u) < static_cast<_Tp &&>(__t))
_VXX_COMPARISON(less_equal,
                !(static_cast<_Up &&>(__u) < static_cast<_Tp &&>(__t)))
_VXX_COMPARISON(greater_equal,
                !(static_cast<_Tp &&>(__t) < static_cast<_Up &&>(__u)))
#undef _VXX_COMPARISON
} // namespace ranges
} // namespace __v1
} // namespace std

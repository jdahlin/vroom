// hash [unord.hash].
#pragma once
#include <__v/utility.h>

namespace std
{
inline namespace __v1
{

size_t __hash_bytes(const void *, size_t) noexcept;

// A number is its own hash: the tables mix it.  One template has all the numbers, so that none of them is a class before
// a program asks for it
template <class _Tp, int = __is_integral(_Tp) || __is_enum(_Tp)
                               ? 1
                               : (__is_floating_point(_Tp) ? 2 : 0)>
struct __number_hash {
    __number_hash() = delete;
    __number_hash(const __number_hash &) = delete;
    __number_hash &operator=(const __number_hash &) = delete;
};
template <class _Tp> struct __number_hash<_Tp, 1> {
    size_t operator()(_Tp __v) const noexcept
    {
        if constexpr (sizeof(_Tp) > sizeof(size_t))
            return static_cast<size_t>(__v ^ (__v >> 64));
        else
            return static_cast<size_t>(__v);
    }
};
template <class _Tp> struct __number_hash<_Tp, 2> {
    size_t operator()(_Tp __v) const noexcept
    {
        // (both zeros are equal)
        const double __d = static_cast<double>(__v);
        return __d == 0 ? 0 : __builtin_bit_cast(size_t, __d);
    }
};
template <class _Tp> struct hash : __number_hash<_Tp> {};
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

} // namespace __v1
} // namespace std

// What the containers of nodes share (list, forward_list, the trees and the hash tables), and how containers compare.
#pragma once
#include <__v/memory.h>
#include <__v/operations.h>

namespace std
{
inline namespace __v1
{

// an element after the links that _Links has
template <class _Links, class _Vp> struct __node : _Links {
    union {
        _Vp __v;
    };
    __node()
    {
    }
    template <class... _Args>
    explicit __node(int, _Args &&...__args)
        : __v(static_cast<_Args &&>(__args)...)
    {
    }
    ~__node()
    {
    }
};

template <class _Node, class _Al>
using __node_allocator =
    typename allocator_traits<_Al>::template rebind_alloc<_Node>;

template <class _Node, class _Al, class... _Args>
_Node *__make_node([[maybe_unused]] const _Al &__a, _Args &&...__args)
{
    if constexpr (__is_plain<_Al>) {
        return new _Node(0, static_cast<_Args &&>(__args)...);
    } else {
        __node_allocator<_Node, _Al> __b(__a);
        struct __guard {
            __node_allocator<_Node, _Al> &__b;
            _Node *__n;
            ~__guard()
            {
                if (__n)
                    __v1::__deallocate(__b, __n, 1);
            }
        } __g{__b, __v1::__allocate(__b, 1)};
        _Node *__n = ::new (static_cast<void *>(__g.__n)) _Node;
        allocator_traits<__node_allocator<_Node, _Al>>::construct(
            __b, __builtin_addressof(__n->__v),
            static_cast<_Args &&>(__args)...);
        __g.__n = nullptr;
        return __n;
    }
}
template <class _Al, class _Links, class _Vp>
void __end_node([[maybe_unused]] const _Al &__a,
                __node<_Links, _Vp> *__n) noexcept
{
    if constexpr (__is_plain<_Al>) {
        __n->__v.~_Vp();
        delete __n;
    } else {
        __node_allocator<__node<_Links, _Vp>, _Al> __b(__a);
        allocator_traits<decltype(__b)>::destroy(__b,
                                                 __builtin_addressof(__n->__v));
        __v1::__deallocate(__b, __n, 1);
    }
}
// whether the nodes can be given back without a look at what they have
template <class _Al, class _Vp>
inline constexpr bool __ends_simply =
    __is_plain<_Al> && __is_trivially_destructible(_Vp) &&
    alignof(_Vp) <= __STDCPP_DEFAULT_NEW_ALIGNMENT__;

// [container.node]: a node outside its container.  _Mapped is void for a set
template <class _Node, class _Key, class _Mapped, class _Al> class __node_handle
{
    _Node *__n = nullptr;
    union {
        _Al __a;
    };

  public:
    using allocator_type = _Al;

    constexpr __node_handle() noexcept
    {
    }
    // (for the containers)
    __node_handle(_Node *__m, const _Al &__b) noexcept : __n(__m)
    {
        if (__n)
            ::new (static_cast<void *>(__builtin_addressof(__a))) _Al(__b);
    }
    __node_handle(__node_handle &&__x) noexcept : __n(__x.__n)
    {
        if (__n)
            ::new (static_cast<void *>(__builtin_addressof(__a))) _Al(__x.__a);
        __x.__give();
    }
    __node_handle &operator=(__node_handle &&__x) noexcept
    {
        if (this != __builtin_addressof(__x)) {
            __drop();
            ::new (static_cast<void *>(this))
                __node_handle(static_cast<__node_handle &&>(__x));
        }
        return *this;
    }
    ~__node_handle()
    {
        __drop();
    }
    [[nodiscard]] bool empty() const noexcept
    {
        return !__n;
    }
    explicit operator bool() const noexcept
    {
        return __n;
    }
    _Al get_allocator() const
    {
        return __a;
    }
    _Key &value() const __requires(__is_void(_Mapped))
    {
        return __n->__v;
    }
    _Key &key() const __requires(!__is_void(_Mapped))
    {
        return const_cast<_Key &>(__n->__v.first);
    }
    __add_lvalue_reference(_Mapped) mapped() const
        __requires(!__is_void(_Mapped))
    {
        return __n->__v.second;
    }
    void swap(__node_handle &__x) noexcept
    {
        __node_handle __y(static_cast<__node_handle &&>(__x));
        __x = static_cast<__node_handle &&>(*this);
        *this = static_cast<__node_handle &&>(__y);
    }
    friend void swap(__node_handle &__x, __node_handle &__y) noexcept
    {
        __x.swap(__y);
    }
    _Node *__peek() const noexcept
    {
        return __n;
    }
    _Node *__give() noexcept
    {
        _Node *__m = __n;
        if (__m) {
            __n = nullptr;
            __a.~_Al();
        }
        return __m;
    }

  private:
    void __drop() noexcept
    {
        if (__n) {
            __v1::__end_node(__a, __n);
            __give();
        }
    }
};
template <class _It, class _Handle> struct __node_insertion {
    _It position;
    bool inserted;
    _Handle node;
};

// The key that the arguments of an emplace have, if it can be seen without making the element
template <class _Tp, class _Key> inline constexpr bool __has_key = false;
template <class _T1, class _T2, class _Key>
inline constexpr bool __has_key<pair<_T1, _T2>, _Key> =
    __is_same(__remove_cv(_T1), _Key);
template <class _Key, class _Vp> constexpr const _Key *__key_in() noexcept
{
    return nullptr;
}
template <class _Key, class _Vp, class _Ap, class... _Args>
constexpr const _Key *__key_in([[maybe_unused]] const _Ap &__a,
                               const _Args &...) noexcept
{
    if constexpr (__is_same(_Ap, _Key) &&
                  sizeof...(_Args) == (__is_same(_Key, _Vp) ? 0 : 1))
        return __builtin_addressof(__a);
    else if constexpr (!__is_same(_Key, _Vp) && sizeof...(_Args) == 0 &&
                       __has_key<_Ap, _Key>)
        return __builtin_addressof(__a.first);
    else
        return nullptr;
}

// ---- comparisons [container.opt.reqmts] ----
template <class _Cp> bool __same_elements(const _Cp &__x, const _Cp &__y)
{
    auto __i = __x.begin(), __e = __x.end(), __j = __y.begin(), __f = __y.end();
    for (; __i != __e && __j != __f; (void)++__i, ++__j)
        if (!(*__i == *__j))
            return false;
    return __i == __e && __j == __f;
}
#if __cplusplus >= 202002L
template <class _Cp>
constexpr __synth_result<typename _Cp::value_type>
__order_elements(const _Cp &__x, const _Cp &__y)
{
    auto __i = __x.begin(), __e = __x.end(), __j = __y.begin(), __f = __y.end();
    for (; __i != __e && __j != __f; (void)++__i, ++__j)
        if (auto __c = __v1::__synth_three_way(*__i, *__j); __c != 0)
            return __c;
    return (__i != __e) <=> (__j != __f);
}
#else
template <class _Cp> bool __less_elements(const _Cp &__x, const _Cp &__y)
{
    auto __i = __x.begin(), __e = __x.end(), __j = __y.begin(), __f = __y.end();
    for (; __i != __e && __j != __f; (void)++__i, ++__j) {
        if (*__i < *__j)
            return true;
        if (*__j < *__i)
            return false;
    }
    return __j != __f;
}
#endif
#define _VXX_ALL(...) __VA_ARGS__
#define _VXX_RELATION(__params, __type, __op, ...)                             \
    template <_VXX_ALL __params>                                               \
    bool operator __op(const _VXX_ALL __type &__x, const _VXX_ALL __type &__y) \
    {                                                                          \
        return __VA_ARGS__;                                                    \
    }
#if __cplusplus >= 202002L
#define _VXX_UNEQUAL(__params, __type)
#define _VXX_ORDER(__params, __type)                                           \
    template <_VXX_ALL __params>                                               \
    __synth_result<typename _VXX_ALL __type::value_type> operator<=>(          \
        const _VXX_ALL __type &__x, const _VXX_ALL __type &__y)                \
    {                                                                          \
        return __v1::__order_elements(__x, __y);                               \
    }
#else
#define _VXX_UNEQUAL(__params, __type)                                         \
    _VXX_RELATION(__params, __type, !=, !(__x == __y))
#define _VXX_ORDER(__params, __type)                                           \
    _VXX_RELATION(__params, __type, <, __v1::__less_elements(__x, __y))        \
    _VXX_RELATION(__params, __type, >, __v1::__less_elements(__y, __x))        \
    _VXX_RELATION(__params, __type, <=, !__v1::__less_elements(__y, __x))      \
    _VXX_RELATION(__params, __type, >=, !__v1::__less_elements(__x, __y))
#endif
#define _VXX_SWAP(__params, __type)                                            \
    template <_VXX_ALL __params>                                               \
    void swap(_VXX_ALL __type &__x,                                            \
              _VXX_ALL __type &__y) noexcept(noexcept(__x.swap(__y)))          \
    {                                                                          \
        __x.swap(__y);                                                         \
    }

} // namespace __v1
} // namespace std

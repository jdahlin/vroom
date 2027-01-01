// unique_ptr [unique.ptr].
#pragma once
#include <__v/memory.h>
#include <__v/operations.h>
#include <__v/hash.h>

namespace std
{
inline namespace __v1
{

// _Up (*)[] converts to _Ep (*)[]: only qualifiers are added.  (Not written so:
// there is no array of an abstract class)
template <class _Up, class _Ep>
inline constexpr bool __only_qualifies =
    __is_convertible(_Up *, _Ep *) &&
    (!__is_class(_Ep) || __is_same(__remove_cv(_Up), __remove_cv(_Ep)));

template <class _Tp> struct default_delete {
    using __primary =
        void; // (not a program's specialization, [namespace.std]/2)
    constexpr default_delete() noexcept = default;
    template <class _Up, enable_if_t<__is_convertible(_Up *, _Tp *), int> = 0>
    _VXX_CONSTEXPR20 default_delete(const default_delete<_Up> &) noexcept
    {
    }
    _VXX_CONSTEXPR20 void operator()(_Tp *__p) const
    {
        static_assert(sizeof(_Tp) > 0,
                      "the type is complete [unique.ptr.dltr.dflt]/4");
        delete __p;
    }
};
template <class _Tp> struct default_delete<_Tp[]> {
    constexpr default_delete() noexcept = default;
    template <class _Up, enable_if_t<__only_qualifies<_Up, _Tp>, int> = 0>
    _VXX_CONSTEXPR20 default_delete(const default_delete<_Up[]> &) noexcept
    {
    }
    template <class _Up, enable_if_t<__only_qualifies<_Up, _Tp>, int> = 0>
    _VXX_CONSTEXPR20 void operator()(_Up *__p) const
    {
        static_assert(sizeof(_Up) > 0,
                      "the type is complete [unique.ptr.dltr.dflt1]/4");
        delete[] __p;
    }
};

// whether a deleter is the standard's own for one object, and what it does can be done without it: a class may have made
// it a friend, for a destructor or an operator delete that is private
template <class _Dp, class = void>
inline constexpr bool __deletes_plainly = false;
template <class _Tp>
inline constexpr bool __deletes_plainly<
    default_delete<_Tp>, typename default_delete<_Tp>::__primary> =
    __requires(_Tp * __p)
{
    delete __p;
};

template <class _Tp, class _Dp, class = void> struct __pointer_of {
    using type = _Tp *;
};
template <class _Tp, class _Dp>
struct __pointer_of<_Tp, _Dp,
                    void_t<typename remove_reference_t<_Dp>::pointer>> {
    using type = typename remove_reference_t<_Dp>::pointer;
};
template <class _Tp> struct __pointer_of<_Tp, default_delete<_Tp>, void> {
    using type = _Tp *;
};
template <class _Tp> struct __pointer_of<_Tp, default_delete<_Tp[]>, void> {
    using type = _Tp *;
};

// T and T[] are one template: they differ in what reaches the object, and in which pointers they take
template <class _Tp, class _Dp = default_delete<_Tp>> class unique_ptr
{
    using _Ep = __remove_extent(_Tp);
    static constexpr bool __several = __is_array(_Tp);

  public:
    using pointer = typename __pointer_of<_Ep, _Dp>::type;
    using element_type = _Ep;
    using deleter_type = _Dp;

  private:
    pointer __p;
    [[__no_unique_address__]] _Dp __d;
    template <class, class> friend class unique_ptr;

    // [unique.ptr.runtime.ctor]/2
    template <class _Up>
    static constexpr bool __takes =
        !__several || __is_same(_Up, pointer) || __is_same(_Up, nullptr_t) ||
        (__is_same(pointer, _Ep *) && __is_pointer(_Up) &&
         __only_qualifies<__remove_pointer(_Up), _Ep>);
    template <class _Up, class _Ep2>
    static constexpr bool __takes_from =
        __is_convertible(typename unique_ptr<_Up, _Ep2>::pointer, pointer) &&
        (__several
             ? __is_array(_Up) && __only_qualifies<__remove_extent(_Up), _Ep>
             : !__is_array(_Up));
    static constexpr bool __makes_deleter =
        __is_constructible(_Dp) && !__is_pointer(_Dp);

  public:
    template <
        class _Dq = _Dp,
        enable_if_t<__is_constructible(_Dq) && !__is_pointer(_Dq), int> = 0>
    constexpr unique_ptr() noexcept : __p(), __d()
    {
    }
    template <
        class _Dq = _Dp,
        enable_if_t<__is_constructible(_Dq) && !__is_pointer(_Dq), int> = 0>
    constexpr unique_ptr(nullptr_t) noexcept : __p(), __d()
    {
    }
    // (the conversion to `pointer` is the caller's, who may have access to a
    // base that the library has not; only an array's pointer is deduced)
    template <
        class _Dq = _Dp,
        enable_if_t<!__several && __is_constructible(_Dq) && !__is_pointer(_Dq),
                    int> = 0>
    _VXX_CONSTEXPR20 explicit unique_ptr(pointer __q) noexcept : __p(__q), __d()
    {
    }
    template <class _Up, class _Dq = _Dp,
              enable_if_t<__several &&
                              __takes<_Up> &&__is_convertible(_Up, pointer) &&
                              !__is_same(_Up, nullptr_t) &&
                              __is_constructible(_Dq) && !__is_pointer(_Dq),
                          int> = 0>
    _VXX_CONSTEXPR20 explicit unique_ptr(_Up __q) noexcept : __p(__q), __d()
    {
    }
    template <class _Dq = _Dp,
              enable_if_t<!__several && __is_constructible(_Dq, const _Dq &),
                          int> = 0>
    _VXX_CONSTEXPR20 unique_ptr(pointer __q,
                                const __type_identity_t<_Dq> &__e) noexcept
        : __p(__q), __d(__e)
    {
    }
    template <class _Up, class _Dq = _Dp,
              enable_if_t<__several &&
                              __takes<_Up> &&__is_convertible(_Up, pointer) &&
                              __is_constructible(_Dq, const _Dq &),
                          int> = 0>
    _VXX_CONSTEXPR20 unique_ptr(_Up __q,
                                const __type_identity_t<_Dq> &__e) noexcept
        : __p(__q), __d(__e)
    {
    }
    template <class _Dq = _Dp, enable_if_t<!__several && !__is_reference(_Dq) &&
                                               __is_constructible(_Dq, _Dq &&),
                                           int> = 0>
    _VXX_CONSTEXPR20 unique_ptr(pointer __q,
                                __type_identity_t<_Dq> &&__e) noexcept
        : __p(__q), __d(static_cast<_Dq &&>(__e))
    {
    }
    template <class _Up, class _Dq = _Dp,
              enable_if_t<
                  __several && __takes<_Up> &&__is_convertible(_Up, pointer) &&
                      !__is_reference(_Dq) && __is_constructible(_Dq, _Dq &&),
                  int> = 0>
    _VXX_CONSTEXPR20 unique_ptr(_Up __q, __type_identity_t<_Dq> &&__e) noexcept
        : __p(__q), __d(static_cast<_Dq &&>(__e))
    {
    }
    _VXX_CONSTEXPR20 unique_ptr(unique_ptr &&__x) noexcept
        : __p(__x.__p), __d(static_cast<_Dp &&>(__x.__d))
    {
        __x.__p = pointer();
    }
    template <
        class _Up, class _Ep2,
        enable_if_t<__takes_from<_Up, _Ep2> &&
                        (__is_reference(_Dp) ? __is_same(_Dp, _Ep2)
                                             : __is_convertible(_Ep2, _Dp)),
                    int> = 0>
    _VXX_CONSTEXPR20 unique_ptr(unique_ptr<_Up, _Ep2> &&__x) noexcept
        : __p(__x.__p), __d(static_cast<_Ep2 &&>(__x.__d))
    {
        __x.__p = typename unique_ptr<_Up, _Ep2>::pointer();
    }
    _VXX_CONSTEXPR20 ~unique_ptr()
    {
        if constexpr (__deletes_plainly<_Dp>) {
            static_assert(sizeof(_Ep) > 0,
                          "the type is complete [unique.ptr.dltr.dflt]/4");
            delete __p;
        } else if (__p != nullptr) {
            __d(__p);
        }
    }
    _VXX_CONSTEXPR20 unique_ptr &operator=(unique_ptr &&__x) noexcept
    {
        reset(__x.release());
        __d = static_cast<_Dp &&>(__x.__d);
        return *this;
    }
    template <
        class _Up, class _Ep2,
        enable_if_t<__takes_from<_Up, _Ep2> &&__is_assignable(_Dp &, _Ep2 &&),
                    int> = 0>
    _VXX_CONSTEXPR20 unique_ptr &operator=(unique_ptr<_Up, _Ep2> &&__x) noexcept
    {
        reset(__x.release());
        __d = static_cast<_Ep2 &&>(__x.__d);
        return *this;
    }
    _VXX_CONSTEXPR20 unique_ptr &operator=(nullptr_t) noexcept
    {
        reset();
        return *this;
    }

    _VXX_CONSTEXPR20 __add_lvalue_reference(_Ep) operator*() const
        __requires(!__several)
    {
        return *__p;
    }
    _VXX_CONSTEXPR20 pointer operator->() const noexcept __requires(!__several)
    {
        return __p;
    }
    _VXX_CONSTEXPR20 __add_lvalue_reference(_Ep) operator[](size_t __i) const
        __requires(__several)
    {
        return __p[__i];
    }
    _VXX_CONSTEXPR20 pointer get() const noexcept
    {
        return __p;
    }
    _VXX_CONSTEXPR20 __remove_reference_t(_Dp) &get_deleter() noexcept
    {
        return __d;
    }
    _VXX_CONSTEXPR20 const __remove_reference_t(_Dp) &
    get_deleter() const noexcept
    {
        return __d;
    }
    _VXX_CONSTEXPR20 explicit operator bool() const noexcept
    {
        return __p != nullptr;
    }
    _VXX_CONSTEXPR20 pointer release() noexcept
    {
        pointer __q = __p;
        __p = pointer();
        return __q;
    }
    template <
        class _Up = pointer,
        enable_if_t<__takes<_Up> &&__is_convertible(_Up, pointer), int> = 0>
    _VXX_CONSTEXPR20 void reset(_Up __q) noexcept
    {
        pointer __old = __p;
        __p = __q;
        if (__old != nullptr)
            __d(__old);
    }
    _VXX_CONSTEXPR20 void reset() noexcept
    {
        pointer __old = __p;
        __p = pointer();
        if (__old != nullptr)
            __d(__old);
    }
    _VXX_CONSTEXPR20 void swap(unique_ptr &__x) noexcept
    {
        using __v1::swap;
        swap(__p, __x.__p);
        swap(__d, __x.__d);
    }
};
template <class _Tp, class _Dp>
inline constexpr bool __is_relocatable<unique_ptr<_Tp, _Dp>> =
    __is_trivially_copyable(typename unique_ptr<_Tp, _Dp>::pointer) &&
    (__is_reference(_Dp) || __is_relocatable<_Dp>);

template <class _Tp, class... _Args>
_VXX_CONSTEXPR20 enable_if_t<!__is_array(_Tp), unique_ptr<_Tp>>
make_unique(_Args &&...__args)
{
    return unique_ptr<_Tp>(new _Tp(static_cast<_Args &&>(__args)...));
}
template <class _Tp>
_VXX_CONSTEXPR20 enable_if_t<__is_unbounded_array(_Tp), unique_ptr<_Tp>>
make_unique(size_t __n)
{
    return unique_ptr<_Tp>(new __remove_extent(_Tp)[__n]());
}
template <class _Tp, class... _Args>
enable_if_t<__is_bounded_array(_Tp)> make_unique(_Args &&...) = delete;
#if __cplusplus >= 202002L
template <class _Tp>
constexpr enable_if_t<!__is_array(_Tp), unique_ptr<_Tp>>
make_unique_for_overwrite()
{
    return unique_ptr<_Tp>(new _Tp);
}
template <class _Tp>
constexpr enable_if_t<__is_unbounded_array(_Tp), unique_ptr<_Tp>>
make_unique_for_overwrite(size_t __n)
{
    return unique_ptr<_Tp>(new __remove_extent(_Tp)[__n]);
}
#endif
template <class _Tp, class _Dp>
_VXX_CONSTEXPR20 enable_if_t<is_swappable_v<_Dp>>
swap(unique_ptr<_Tp, _Dp> &__x, unique_ptr<_Tp, _Dp> &__y) noexcept
{
    __x.swap(__y);
}

template <class _Tp, class _Dp, class _Up, class _Ep>
_VXX_CONSTEXPR20 bool operator==(const unique_ptr<_Tp, _Dp> &__x,
                                 const unique_ptr<_Up, _Ep> &__y)
{
    return __x.get() == __y.get();
}
template <class _Tp, class _Dp>
_VXX_CONSTEXPR20 bool operator==(const unique_ptr<_Tp, _Dp> &__x,
                                 nullptr_t) noexcept
{
    return !__x;
}
#define _VXX_COMPARE(__op, _LESS)                                              \
    template <class _Tp, class _Dp, class _Up, class _Ep>                      \
    bool operator __op(const unique_ptr<_Tp, _Dp> &__x,                        \
                       const unique_ptr<_Up, _Ep> &__y)                        \
    {                                                                          \
        return _LESS;                                                          \
    }
_VXX_COMPARE(<, less<>()(__x.get(), __y.get()))
_VXX_COMPARE(>, less<>()(__y.get(), __x.get()))
_VXX_COMPARE(<=, !less<>()(__y.get(), __x.get()))
_VXX_COMPARE(>=, !less<>()(__x.get(), __y.get()))
#undef _VXX_COMPARE
#if __cplusplus >= 202002L
template <class _Tp, class _Dp, class _Up, class _Ep>
auto operator<=>(const unique_ptr<_Tp, _Dp> &__x,
                 const unique_ptr<_Up, _Ep> &__y)
    -> decltype(__x.get() <=> __y.get())
{
    return __x.get() <=> __y.get();
}
#else
template <class _Tp, class _Dp, class _Up, class _Ep>
bool operator!=(const unique_ptr<_Tp, _Dp> &__x,
                const unique_ptr<_Up, _Ep> &__y)
{
    return !(__x.get() == __y.get());
}
template <class _Tp, class _Dp>
bool operator==(nullptr_t, const unique_ptr<_Tp, _Dp> &__x) noexcept
{
    return !__x;
}
template <class _Tp, class _Dp>
bool operator!=(const unique_ptr<_Tp, _Dp> &__x, nullptr_t) noexcept
{
    return static_cast<bool>(__x);
}
template <class _Tp, class _Dp>
bool operator!=(nullptr_t, const unique_ptr<_Tp, _Dp> &__x) noexcept
{
    return static_cast<bool>(__x);
}
#endif
template <class _Tp, class _Dp> struct hash<unique_ptr<_Tp, _Dp>> {
    size_t operator()(const unique_ptr<_Tp, _Dp> &__x) const
    {
        return hash<typename unique_ptr<_Tp, _Dp>::pointer>()(__x.get());
    }
};

} // namespace __v1
} // namespace std

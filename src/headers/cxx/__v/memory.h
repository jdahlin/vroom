// The part of <memory> that containers need [memory.syn]: allocators, and objects made in raw storage.
#pragma once
#include <__v/iterator.h>
#include <new>

namespace std
{
inline namespace __v1
{

// [specialized.addressof]
template <class _Tp> [[nodiscard]] constexpr _Tp *addressof(_Tp &__t) noexcept
{
    return __builtin_addressof(__t);
}
template <class _Tp> const _Tp *addressof(const _Tp &&) = delete;

// [pointer.traits]
template <class _Ptr, class = void> struct __pointer_element {};
template <template <class, class...> class _Sp, class _Tp, class... _Args>
struct __pointer_element<_Sp<_Tp, _Args...>, void> {
    using element_type = _Tp;
};
template <class _Ptr>
struct __pointer_element<_Ptr, void_t<typename _Ptr::element_type>> {
    using element_type = typename _Ptr::element_type;
};
template <class _Ptr, class = void> struct __pointer_difference {
    using difference_type = ptrdiff_t;
};
template <class _Ptr>
struct __pointer_difference<_Ptr, void_t<typename _Ptr::difference_type>> {
    using difference_type = typename _Ptr::difference_type;
};
template <class _Ptr, class _Up, class = void> struct __pointer_rebind {};
template <template <class, class...> class _Sp, class _Tp, class... _Args,
          class _Up>
struct __pointer_rebind<_Sp<_Tp, _Args...>, _Up, void> {
    using type = _Sp<_Up, _Args...>;
};
template <class _Ptr, class _Up>
struct __pointer_rebind<_Ptr, _Up,
                        void_t<typename _Ptr::template rebind<_Up>>> {
    using type = typename _Ptr::template rebind<_Up>;
};
template <class _Ptr, class = void> struct __pointer_traits {};
template <class _Ptr>
struct __pointer_traits<_Ptr,
                        void_t<typename __pointer_element<_Ptr>::element_type>>
    : __pointer_difference<_Ptr> {
    using pointer = _Ptr;
    using element_type = typename __pointer_element<_Ptr>::element_type;
    template <class _Up>
    using rebind = typename __pointer_rebind<_Ptr, _Up>::type;
    static _VXX_CONSTEXPR20 _Ptr pointer_to(
        conditional_t<__is_void(element_type), __nothing, element_type> &__r)
    {
        return _Ptr::pointer_to(__r);
    }
};
template <class _Ptr> struct pointer_traits : __pointer_traits<_Ptr> {};
template <class _Tp> struct pointer_traits<_Tp *> {
    using pointer = _Tp *;
    using element_type = _Tp;
    using difference_type = ptrdiff_t;
    template <class _Up> using rebind = _Up *;
    static _VXX_CONSTEXPR20 _Tp *
    pointer_to(conditional_t<__is_void(_Tp), __nothing, _Tp> &__r) noexcept
    {
        return __builtin_addressof(__r);
    }
};

#if __cplusplus >= 202002L
// [pointer.conversion]
template <class _Tp> constexpr _Tp *to_address(_Tp *__p) noexcept
{
    static_assert(!__is_function(_Tp));
    return __p;
}
template <class _Ptr> constexpr auto to_address(const _Ptr &__p) noexcept
{
    if constexpr (requires { pointer_traits<_Ptr>::to_address(__p); })
        return pointer_traits<_Ptr>::to_address(__p);
    else
        return __v1::to_address(__p.operator->());
}
#endif

// [ptr.align]
inline void *align(size_t __to, size_t __size, void *&__p, size_t &__left)
{
    const size_t __skip = -reinterpret_cast<size_t>(__p) & (__to - 1);
    if (__left < __size || __skip > __left - __size)
        return nullptr;
    __left -= __skip;
    return __p = static_cast<char *>(__p) + __skip;
}

// [default.allocator]
template <class _Tp> class allocator
{
  public:
    using value_type = _Tp;
    using size_type = size_t;
    using difference_type = ptrdiff_t;
    using propagate_on_container_move_assignment = true_type;
    using __primary =
        void; // (not a program's specialization, [namespace.std]/2)
#if __cplusplus < 202002L
    using pointer = _Tp *;
    using const_pointer = const _Tp *;
    using reference = __add_lvalue_reference(_Tp);
    using const_reference = __add_lvalue_reference(const _Tp);
    template <class _Up> struct rebind {
        using other = allocator<_Up>;
    };
#endif
#if __cplusplus <= 202302L
    using is_always_equal = true_type;
#endif
    constexpr allocator() noexcept = default;
    constexpr allocator(const allocator &) noexcept = default;
    allocator &operator=(const allocator &) = default;
    template <class _Up> constexpr allocator(const allocator<_Up> &) noexcept
    {
    }
    _VXX_CONSTEXPR20 ~allocator() = default;

    [[nodiscard]] _VXX_CONSTEXPR20 _Tp *allocate(size_t __n)
    {
        if (__n > static_cast<size_t>(-1) / sizeof(_Tp))
            __v1::__throw_bad_array_new_length();
        if constexpr (alignof(_Tp) > __STDCPP_DEFAULT_NEW_ALIGNMENT__)
            return static_cast<_Tp *>(__builtin_operator_new(
                __n * sizeof(_Tp), static_cast<align_val_t>(alignof(_Tp))));
        else
            return static_cast<_Tp *>(
                __builtin_operator_new(__n * sizeof(_Tp)));
    }
    _VXX_CONSTEXPR20 void deallocate(_Tp *__p, [[maybe_unused]] size_t __n)
    {
        if constexpr (alignof(_Tp) > __STDCPP_DEFAULT_NEW_ALIGNMENT__)
            __builtin_operator_delete(__p, __n * sizeof(_Tp),
                                      static_cast<align_val_t>(alignof(_Tp)));
        else
            __builtin_operator_delete(__p, __n * sizeof(_Tp));
    }
#if __cplusplus < 202002L
    _Tp *allocate(size_t __n, const void *)
    {
        return allocate(__n);
    }
    template <class _Up, class... _Args>
    void construct(_Up *__p, _Args &&...__args)
    {
        ::new (static_cast<void *>(__p)) _Up(static_cast<_Args &&>(__args)...);
    }
    template <class _Up> void destroy(_Up *__p)
    {
        __p->~_Up();
    }
    size_t max_size() const noexcept
    {
        return static_cast<size_t>(-1) / sizeof(_Tp);
    }
    _Tp *address(_Tp &__r) const noexcept
    {
        return __builtin_addressof(__r);
    }
    const _Tp *address(const _Tp &__r) const noexcept
    {
        return __builtin_addressof(__r);
    }
#endif
};
#if __cplusplus < 202002L
template <> class allocator<void>
{
  public:
    using value_type = void;
    using pointer = void *;
    using const_pointer = const void *;
    using propagate_on_container_move_assignment = true_type;
    using is_always_equal = true_type;
    template <class _Up> struct rebind {
        using other = allocator<_Up>;
    };
};
#endif
template <class _Tp, class _Up>
_VXX_CONSTEXPR20 bool operator==(const allocator<_Tp> &,
                                 const allocator<_Up> &) noexcept
{
    return true;
}
#if __cplusplus < 202002L
template <class _Tp, class _Up>
bool operator!=(const allocator<_Tp> &, const allocator<_Up> &) noexcept
{
    return false;
}
#endif

// whether an allocator is the standard's own, whose construct and destroy nobody sees
template <class _Al, class = void> inline constexpr bool __is_plain = false;
template <class _Tp>
inline constexpr bool
    __is_plain<allocator<_Tp>, typename allocator<_Tp>::__primary> = true;
// An extension of ours, for an allocator of a program: T *reallocate(T *p, size_t old, size_t n) gives p's n objects of old
// places n places, where they are or elsewhere (null: none yet).  An arena makes its last array longer so.  A container
// then asks no construct() or destroy() of it.  Another library does not ask for it, and allocates and copies
template <class _Al, class = void> inline constexpr bool __extends = false;
template <class _Al>
inline constexpr bool
    __extends<_Al, void_t<decltype(declval<_Al &>().reallocate(
                       static_cast<typename _Al::value_type *>(nullptr),
                       size_t(), size_t()))>> = true;

// [allocator.traits].  __member_X<A, D>: A::X, or D where there is none
#define _VXX_MEMBER(__name)                                                    \
    template <class _Al, class _Default, class = void>                         \
    struct __member_##__name {                                                 \
        using type = _Default;                                                 \
    };                                                                         \
    template <class _Al, class _Default>                                       \
    struct __member_##__name<_Al, _Default, void_t<typename _Al::__name>> {    \
        using type = typename _Al::__name;                                     \
    };
_VXX_MEMBER(pointer)
_VXX_MEMBER(const_pointer)
_VXX_MEMBER(void_pointer)
_VXX_MEMBER(const_void_pointer)
_VXX_MEMBER(difference_type)
_VXX_MEMBER(size_type)
_VXX_MEMBER(propagate_on_container_copy_assignment)
_VXX_MEMBER(propagate_on_container_move_assignment)
_VXX_MEMBER(propagate_on_container_swap)
_VXX_MEMBER(is_always_equal)
#undef _VXX_MEMBER
template <class _Al, class _Up> struct __rebind_first {};
template <template <class, class...> class _Sp, class _Tp, class... _Args,
          class _Up>
struct __rebind_first<_Sp<_Tp, _Args...>, _Up> {
    using type = _Sp<_Up, _Args...>;
};
// (an allocator's own rebind goes first)
template <class _Al, class _Up, class = void>
struct __rebind_alloc : __rebind_first<_Al, _Up> {};
template <class _Al, class _Up>
struct __rebind_alloc<_Al, _Up,
                      void_t<typename _Al::template rebind<_Up>::other>> {
    using type = typename _Al::template rebind<_Up>::other;
};
template <class _Void, class _Al, class... _Args>
inline constexpr bool __has_construct = false;
template <class _Al, class _Tp, class... _Args>
inline constexpr bool
    __has_construct<void_t<decltype(declval<_Al &>().construct(
                        declval<_Tp *>(), declval<_Args>()...))>,
                    _Al, _Tp, _Args...> = true;
template <class _Al, class _Tp, class = void>
inline constexpr bool __has_destroy = false;
template <class _Al, class _Tp>
inline constexpr bool __has_destroy<
    _Al, _Tp, void_t<decltype(declval<_Al &>().destroy(declval<_Tp *>()))>> =
    true;
template <class _Al, class = void> inline constexpr bool __has_max_size = false;
template <class _Al>
inline constexpr bool
    __has_max_size<_Al, void_t<decltype(declval<const _Al &>().max_size())>> =
        true;
template <class _Al, class = void> inline constexpr bool __has_select = false;
template <class _Al>
inline constexpr bool __has_select<
    _Al, void_t<decltype(declval<const _Al &>()
                             .select_on_container_copy_construction())>> = true;
template <class _Al, class _Hint, class = void>
inline constexpr bool __has_hint = false;
template <class _Al, class _Hint>
inline constexpr bool __has_hint<_Al, _Hint,
                                 void_t<decltype(declval<_Al &>().allocate(
                                     size_t(1), declval<const _Hint &>()))>> =
    true;

template <class _Al> struct allocator_traits {
    using allocator_type = _Al;
    using value_type = typename _Al::value_type;
    using pointer = typename __member_pointer<_Al, value_type *>::type;
    using const_pointer = typename __member_const_pointer<
        _Al, typename pointer_traits<pointer>::template rebind<
                 const value_type>>::type;
    using void_pointer = typename __member_void_pointer<
        _Al, typename pointer_traits<pointer>::template rebind<void>>::type;
    using const_void_pointer = typename __member_const_void_pointer<
        _Al,
        typename pointer_traits<pointer>::template rebind<const void>>::type;
    using difference_type = typename __member_difference_type<
        _Al, typename pointer_traits<pointer>::difference_type>::type;
    using size_type =
        typename __member_size_type<_Al,
                                    __make_unsigned(difference_type)>::type;
    using propagate_on_container_copy_assignment =
        typename __member_propagate_on_container_copy_assignment<
            _Al, false_type>::type;
    using propagate_on_container_move_assignment =
        typename __member_propagate_on_container_move_assignment<
            _Al, false_type>::type;
    using propagate_on_container_swap =
        typename __member_propagate_on_container_swap<_Al, false_type>::type;
    using is_always_equal =
        typename __member_is_always_equal<_Al,
                                          bool_constant<__is_empty(_Al)>>::type;
    template <class _Up>
    using rebind_alloc = typename __rebind_alloc<_Al, _Up>::type;
    template <class _Up>
    using rebind_traits = allocator_traits<rebind_alloc<_Up>>;

    [[nodiscard]] static _VXX_CONSTEXPR20 pointer allocate(_Al &__a,
                                                           size_type __n)
    {
        return __a.allocate(__n);
    }
    [[nodiscard]] static _VXX_CONSTEXPR20 pointer allocate(
        _Al &__a, size_type __n, [[maybe_unused]] const_void_pointer __hint)
    {
        if constexpr (__has_hint<_Al, const_void_pointer>)
            return __a.allocate(__n, __hint);
        else
            return __a.allocate(__n);
    }
    static _VXX_CONSTEXPR20 void deallocate(_Al &__a, pointer __p,
                                            size_type __n)
    {
        __a.deallocate(__p, __n);
    }
    template <class _Tp, class... _Args>
    static _VXX_CONSTEXPR20 void construct([[maybe_unused]] _Al &__a, _Tp *__p,
                                           _Args &&...__args)
    {
        if constexpr (__has_construct<void, _Al, _Tp, _Args...>)
            __a.construct(__p, static_cast<_Args &&>(__args)...);
        else
            ::new (static_cast<void *>(__p))
                _Tp(static_cast<_Args &&>(__args)...);
    }
    template <class _Tp>
    static _VXX_CONSTEXPR20 void destroy([[maybe_unused]] _Al &__a, _Tp *__p)
    {
        if constexpr (__has_destroy<_Al, _Tp>)
            __a.destroy(__p);
        else
            __p->~_Tp();
    }
    static _VXX_CONSTEXPR20 size_type
    max_size([[maybe_unused]] const _Al &__a) noexcept
    {
        if constexpr (__has_max_size<_Al>)
            return __a.max_size();
        else
            return static_cast<size_type>(-1) / sizeof(value_type);
    }
    static _VXX_CONSTEXPR20 _Al
    select_on_container_copy_construction(const _Al &__a)
    {
        if constexpr (__has_select<_Al>)
            return __a.select_on_container_copy_construction();
        else
            return __a;
    }
};

// The standard allocator's own, which looks for nothing: naming a container asks for it, so it is the most expensive
// template of a program.  (A program's specialization of allocator has T * too, [namespace.std]/2)
template <class _Tp> struct allocator_traits<allocator<_Tp>> {
    using allocator_type = allocator<_Tp>;
    using value_type = _Tp;
    using pointer = _Tp *;
    using const_pointer = const _Tp *;
    using void_pointer = void *;
    using const_void_pointer = const void *;
    using difference_type = ptrdiff_t;
    using size_type = size_t;
    using propagate_on_container_copy_assignment = false_type;
    using propagate_on_container_move_assignment = true_type;
    using propagate_on_container_swap = false_type;
    using is_always_equal = true_type;
    template <class _Up> using rebind_alloc = allocator<_Up>;
    template <class _Up> using rebind_traits = allocator_traits<allocator<_Up>>;

    [[nodiscard]] static _VXX_CONSTEXPR20 _Tp *allocate(allocator<_Tp> &__a,
                                                        size_t __n)
    {
        return __a.allocate(__n);
    }
    [[nodiscard]] static _VXX_CONSTEXPR20 _Tp *
    allocate(allocator<_Tp> &__a, size_t __n, const void *)
    {
        return __a.allocate(__n);
    }
    static _VXX_CONSTEXPR20 void deallocate(allocator<_Tp> &__a, _Tp *__p,
                                            size_t __n)
    {
        __a.deallocate(__p, __n);
    }
    template <class _Up, class... _Args>
    static _VXX_CONSTEXPR20 void construct([[maybe_unused]] allocator<_Tp> &__a,
                                           _Up *__p, _Args &&...__args)
    {
        if constexpr (!__is_plain<allocator<_Tp>> &&
                      __has_construct<void, allocator<_Tp>, _Up, _Args...>)
            __a.construct(__p, static_cast<_Args &&>(__args)...);
        else
            ::new (static_cast<void *>(__p))
                _Up(static_cast<_Args &&>(__args)...);
    }
    template <class _Up>
    static _VXX_CONSTEXPR20 void destroy(allocator<_Tp> &, _Up *__p)
    {
        __p->~_Up();
    }
    static _VXX_CONSTEXPR20 size_t max_size(const allocator<_Tp> &) noexcept
    {
        return static_cast<size_t>(-1) / sizeof(_Tp);
    }
    static _VXX_CONSTEXPR20 allocator<_Tp>
    select_on_container_copy_construction(const allocator<_Tp> &__a)
    {
        return __a;
    }
};

// [specialized.destroy]
template <class _Tp> _VXX_CONSTEXPR20 void destroy_at(_Tp *__p)
{
    if constexpr (__is_array(_Tp)) {
        for (auto &__e : *__p)
            __v1::destroy_at(__builtin_addressof(__e));
    } else {
        __p->~_Tp();
    }
}
#if __cplusplus >= 202002L
template <class _Tp, class... _Args,
          class = decltype(::new (static_cast<void *>(nullptr))
                               _Tp(declval<_Args>()...))>
constexpr _Tp *construct_at(_Tp *__p, _Args &&...__args)
{
    return ::new (static_cast<void *>(__p))
        _Tp(static_cast<_Args &&>(__args)...);
}
#endif
template <class _It> _VXX_CONSTEXPR20 void destroy(_It __first, _It __last)
{
    if constexpr (!__is_trivially_destructible(__value_of<_It>))
        for (; __first != __last; ++__first)
            __v1::destroy_at(__builtin_addressof(*__first));
}
template <class _It, class _Size>
_VXX_CONSTEXPR20 _It destroy_n(_It __first, _Size __n)
{
    for (; __n > 0; (void)++__first, --__n)
        __v1::destroy_at(__builtin_addressof(*__first));
    return __first;
}

// ---- ranges of objects in a container's storage ----
//
// _Al is the container's allocator.  A plain one is never called: its construct is a placement new.

// whether moving an object and ending the old one's life is a copy of its bytes.  The library says it of its own types
template <class _Tp>
inline constexpr bool __is_relocatable = __is_trivially_copyable(_Tp);

template <class _Al, class _Tp, class... _Args>
_VXX_CONSTEXPR20 void __construct([[maybe_unused]] _Al &__a, _Tp *__p,
                                  _Args &&...__args)
{
    if constexpr (__is_plain<_Al>)
        ::new (static_cast<void *>(__p)) _Tp(static_cast<_Args &&>(__args)...);
    else
        allocator_traits<_Al>::construct(__a, __p,
                                         static_cast<_Args &&>(__args)...);
}
template <class _Al, class _Tp>
_VXX_CONSTEXPR20 void __destroy([[maybe_unused]] _Al &__a, _Tp *__first,
                                _Tp *__last) noexcept
{
    if constexpr (!__is_plain<_Al>) {
        for (; __first != __last; ++__first)
            allocator_traits<_Al>::destroy(__a, __first);
    } else if constexpr (!__is_trivially_destructible(_Tp)) {
        for (; __first != __last; ++__first)
            __first->~_Tp();
    }
}
// ends the lives of what was made when an exception leaves; `__first = __at` when all went well
template <class _Al, class _Tp> struct __undo {
    _Al &__a;
    _Tp *__first;
    _Tp *__at;
    _VXX_CONSTEXPR20 ~__undo()
    {
        __v1::__destroy(__a, __first, __at);
    }
};
template <class _Al, class _It, class _End, class _Tp>
_VXX_CONSTEXPR20 _Tp *__construct_copies(_Al &__a, _It __first, _End __last,
                                         _Tp *__to)
{
    if constexpr (__is_plain<_Al> && __is_pointer(_It) &&
                  __is_same(__remove_cv(__remove_pointer(_It)), _Tp) &&
                  __is_trivially_copyable(_Tp) &&
                  __is_trivially_constructible(_Tp, decltype(*__first)))
        if (!__builtin_is_constant_evaluated()) {
            if (__first != __last)
                __builtin_memcpy(static_cast<void *>(__to), __first,
                                 static_cast<size_t>(__last - __first) *
                                     sizeof(_Tp));
            return __to + (__last - __first);
        }
    __undo<_Al, _Tp> __made{__a, __to, __to};
    for (; __first != __last; (void)++__first, ++__made.__at)
        __v1::__construct(__a, __made.__at, *__first);
    return __made.__first = __made.__at;
}
template <class _Al, class _Tp, class... _Value>
_VXX_CONSTEXPR20 _Tp *__construct_n(_Al &__a, _Tp *__to, size_t __n,
                                    const _Value &...__value)
{
    if constexpr (__is_plain<_Al> && sizeof...(_Value) == 0 &&
                  __is_scalar(_Tp) && !__is_member_pointer(_Tp))
        if (!__builtin_is_constant_evaluated()) {
            if (__n)
                __builtin_memset(static_cast<void *>(__to), 0,
                                 __n * sizeof(_Tp));
            return __to + __n;
        }
    __undo<_Al, _Tp> __made{__a, __to, __to};
    for (; __n; (void)--__n, ++__made.__at)
        __v1::__construct(__a, __made.__at, __value...);
    return __made.__first = __made.__at;
}
// moves [first, last) to raw storage and ends the old lives.  When a move may throw and a copy is there, it copies, and
// the old ones are whole if it throws
template <class _Al, class _Tp>
_VXX_CONSTEXPR20 void __relocate(_Al &__a, _Tp *__first, _Tp *__last, _Tp *__to)
{
    if constexpr (__is_plain<_Al> && __is_relocatable<_Tp>)
        if (!__builtin_is_constant_evaluated()) {
            if (__first != __last)
                __builtin_memcpy(static_cast<void *>(__to),
                                 static_cast<const void *>(__first),
                                 static_cast<size_t>(__last - __first) *
                                     sizeof(_Tp));
            return;
        }
    if constexpr (__is_nothrow_constructible(_Tp, _Tp &&) && __is_plain<_Al>) {
        for (; __first != __last; (void)++__first, ++__to) {
            ::new (static_cast<void *>(__to))
                _Tp(static_cast<_Tp &&>(*__first));
            __first->~_Tp();
        }
    } else {
        __undo<_Al, _Tp> __made{__a, __to, __to};
        for (_Tp *__from = __first; __from != __last;
             (void)++__from, ++__made.__at)
            __v1::__construct(__a, __made.__at,
                              __v1::move_if_noexcept(*__from));
        __made.__first = __made.__at;
        __v1::__destroy(__a, __first, __last);
    }
}

// storage for n objects, as a plain address
template <class _Al>
_VXX_CONSTEXPR20 typename _Al::value_type *__allocate(_Al &__a, size_t __n)
{
    if constexpr (__is_plain<_Al>)
        return __a.allocate(__n);
    else
        return __v1::__to_address(allocator_traits<_Al>::allocate(__a, __n));
}
template <class _Al>
_VXX_CONSTEXPR20 void __deallocate(_Al &__a, typename _Al::value_type *__p,
                                   size_t __n) noexcept
{
    if constexpr (__is_pointer(typename allocator_traits<_Al>::pointer))
        __a.deallocate(__p, __n);
    else
        __a.deallocate(
            pointer_traits<typename allocator_traits<_Al>::pointer>::pointer_to(
                *__p),
            __n);
}
template <class _Al>
inline constexpr bool __moves_allocator =
    allocator_traits<_Al>::propagate_on_container_move_assignment::value;
template <class _Tp>
inline constexpr bool __moves_allocator<allocator<_Tp>> = true;

// [uninitialized.copy] and its like
template <class _It, class _To>
_VXX_CONSTEXPR20 _To uninitialized_copy(_It __first, _It __last, _To __to)
{
    using _Tp = __value_of<_To>;
    if constexpr (__is_pointer(_To)) {
        allocator<_Tp> __a;
        return __v1::__construct_copies(__a, __first, __last, __to);
    } else {
        struct __guard {
            _To __first, __at;
            bool __whole = false;
            ~__guard()
            {
                if (!__whole)
                    __v1::destroy(__first, __at);
            }
        } __made{__to, __to};
        for (; __first != __last; (void)++__first, ++__made.__at)
            ::new (const_cast<void *>(static_cast<const volatile void *>(
                __builtin_addressof(*__made.__at)))) _Tp(*__first);
        __made.__whole = true;
        return __made.__at;
    }
}
template <class _It, class _Size, class _To>
_VXX_CONSTEXPR20 _To uninitialized_copy_n(_It __first, _Size __n, _To __to)
{
    if constexpr (__is_random_access<_It>) {
        return __v1::uninitialized_copy(
            __first, __n > 0 ? __first + __n : __first, __to);
    } else {
        // (an input iterator is not moved past the last element it is asked for)
        struct __guard {
            _To __first, __at;
            bool __whole = false;
            ~__guard()
            {
                if (!__whole)
                    __v1::destroy(__first, __at);
            }
        } __made{__to, __to};
        for (; __n > 0; (void)--__n, (void)++__first, ++__made.__at)
            ::new (const_cast<void *>(static_cast<const volatile void *>(
                __builtin_addressof(*__made.__at)))) __value_of<_To>(*__first);
        __made.__whole = true;
        return __made.__at;
    }
}
template <class _It, class _To>
_VXX_CONSTEXPR20 _To uninitialized_move(_It __first, _It __last, _To __to)
{
    return __v1::uninitialized_copy(move_iterator<_It>(__first),
                                    move_iterator<_It>(__last), __to);
}
template <class _It, class _Size, class _To>
_VXX_CONSTEXPR20 pair<_It, _To> uninitialized_move_n(_It __first, _Size __n,
                                                     _To __to)
{
    _It __last = __v1::next(__first, __n);
    return {__last, __v1::uninitialized_move(__first, __last, __to)};
}
template <class _It, class _Size, class... _Value>
_VXX_CONSTEXPR20 _It __uninitialized_n(_It __first, _Size __n,
                                       const _Value &...__value)
{
    struct __guard {
        _It __first, __at;
        bool __whole = false;
        ~__guard()
        {
            if (!__whole)
                __v1::destroy(__first, __at);
        }
    } __made{__first, __first};
    for (; __n > 0; (void)--__n, ++__made.__at)
        ::new (const_cast<void *>(static_cast<const volatile void *>(
            __builtin_addressof(*__made.__at)))) __value_of<_It>(__value...);
    __made.__whole = true;
    return __made.__at;
}
template <class _It, class _Tp>
_VXX_CONSTEXPR20 void uninitialized_fill(_It __first, _It __last,
                                         const _Tp &__v)
{
    __v1::__uninitialized_n(__first, __v1::distance(__first, __last), __v);
}
template <class _It, class _Size, class _Tp>
_VXX_CONSTEXPR20 _It uninitialized_fill_n(_It __first, _Size __n,
                                          const _Tp &__v)
{
    return __v1::__uninitialized_n(__first, __n, __v);
}
template <class _It>
_VXX_CONSTEXPR20 void uninitialized_value_construct(_It __first, _It __last)
{
    __v1::__uninitialized_n(__first, __v1::distance(__first, __last));
}
template <class _It, class _Size>
_VXX_CONSTEXPR20 _It uninitialized_value_construct_n(_It __first, _Size __n)
{
    return __v1::__uninitialized_n(__first, __n);
}
template <class _It, class _Size>
_VXX_CONSTEXPR20 _It uninitialized_default_construct_n(_It __first, _Size __n)
{
    using _Tp = __value_of<_It>;
    struct __guard {
        _It __first, __at;
        bool __whole = false;
        ~__guard()
        {
            if (!__whole)
                __v1::destroy(__first, __at);
        }
    } __made{__first, __first};
    for (; __n > 0; (void)--__n, ++__made.__at)
        ::new (const_cast<void *>(static_cast<const volatile void *>(
            __builtin_addressof(*__made.__at)))) _Tp;
    __made.__whole = true;
    return __made.__at;
}
template <class _It>
_VXX_CONSTEXPR20 void uninitialized_default_construct(_It __first, _It __last)
{
    __v1::uninitialized_default_construct_n(__first,
                                            __v1::distance(__first, __last));
}

} // namespace __v1
} // namespace std

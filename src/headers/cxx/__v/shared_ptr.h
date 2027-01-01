// shared_ptr [util.smartptr].  The counts and what ends them are no template: __owners, in libv++.a.
#pragma once
#include <__v/exception.h>
#include <__v/memory_order.h>
#include <__v/unique_ptr.h>
#include <functional>
#include <iosfwd>

namespace std
{
inline namespace __v1
{

class bad_weak_ptr : public exception
{
  public:
    bad_weak_ptr() noexcept
    {
    }
    bad_weak_ptr(const bad_weak_ptr &) noexcept = default;
    bad_weak_ptr &operator=(const bad_weak_ptr &) noexcept = default;
    ~bad_weak_ptr() noexcept override;
    const char *what() const noexcept override;
};

// whoever owns an object.  All the shared owners together are one of those that hold the record
struct __owners {
    int __shared = 1;
    int __held = 1;
    enum __request : int { __end_object, __end_record, __find_deleter };
    // one function for each kind of record, in place of a table of virtual functions and the class's type_info
    void *(*__act)(__owners *, __request, const void *);

    explicit __owners(void *(*__f)(__owners *, __request,
                                   const void *)) noexcept
        : __act(__f)
    {
    }
    void __share() noexcept
    {
        __atomic_fetch_add(&__shared, 1, __ATOMIC_RELAXED);
    }
    void __hold() noexcept
    {
        __atomic_fetch_add(&__held, 1, __ATOMIC_RELAXED);
    }
    void __unshare() noexcept;
    void __unhold() noexcept;
    // one more shared owner, unless there is none
    bool __lock() noexcept;
};

template <class _Ptr, class _Dp, class _Al> struct __owners_of : __owners {
    _Ptr __p;
    [[__no_unique_address__]] _Dp __d;
    [[__no_unique_address__]] _Al __a;
    __owners_of(_Ptr __q, _Dp &__e, const _Al &__b)
        : __owners(&__run), __p(__q), __d(static_cast<_Dp &&>(__e)), __a(__b)
    {
    }
    static void *__run(__owners *__base, __request __what,
                       [[maybe_unused]] const void *__type)
    {
        auto *__self = static_cast<__owners_of *>(__base);
        if (__what == __end_object) {
            __self->__d(__self->__p);
        } else if (__what == __end_record) {
            if constexpr (__is_plain<_Al>) {
                delete __self;
            } else {
                typename allocator_traits<_Al>::template rebind_alloc<
                    __owners_of>
                    __b(__self->__a);
                __self->~__owners_of();
                __v1::__deallocate(__b, __self, 1);
            }
#ifdef __cpp_rtti
        } else if (*static_cast<const type_info *>(__type) == typeid(_Dp)) {
            return const_cast<void *>(static_cast<const volatile void *>(
                __builtin_addressof(__self->__d)));
#endif
        }
        return nullptr;
    }
};
// ... with the object in it
template <class _Tp, class _Al> struct __owners_with : __owners {
    [[__no_unique_address__]] _Al __a;
    union {
        __remove_cv(_Tp) __v;
    };
    template <class... _Args>
    explicit __owners_with(const _Al &__b, _Args &&...__args)
        : __owners(&__run), __a(__b)
    {
        if constexpr (__is_plain<_Al>) {
            ::new (static_cast<void *>(__builtin_addressof(
                __v))) __remove_cv(_Tp)(static_cast<_Args &&>(__args)...);
        } else {
            typename allocator_traits<_Al>::template rebind_alloc<
                __remove_cv(_Tp)>
                __c(__a);
            allocator_traits<decltype(__c)>::construct(
                __c, __builtin_addressof(__v),
                static_cast<_Args &&>(__args)...);
        }
    }
    ~__owners_with()
    {
    }
    static void *__run(__owners *__base, __request __what, const void *)
    {
        auto *__self = static_cast<__owners_with *>(__base);
        if constexpr (__is_plain<_Al>) {
            if (__what == __end_object)
                __v1::destroy_at(__builtin_addressof(__self->__v));
            else if (__what == __end_record)
                delete __self;
        } else if (__what == __end_object) {
            typename allocator_traits<_Al>::template rebind_alloc<
                __remove_cv(_Tp)>
                __c(__self->__a);
            allocator_traits<decltype(__c)>::destroy(
                __c, __builtin_addressof(__self->__v));
        } else if (__what == __end_record) {
            typename allocator_traits<_Al>::template rebind_alloc<__owners_with>
                __b(__self->__a);
            __self->~__owners_with();
            __v1::__deallocate(__b, __self, 1);
        }
        return nullptr;
    }
};
// ... or with an array behind it
template <class _Ep> struct __owners_array : __owners {
    size_t __n;
    static constexpr size_t __offset =
        (sizeof(__owners) + sizeof(size_t) + alignof(_Ep) - 1) &
        ~(alignof(_Ep) - 1);
    static constexpr align_val_t __align = static_cast<align_val_t>(
        alignof(_Ep) > alignof(__owners) ? alignof(_Ep) : alignof(__owners));
    explicit __owners_array(size_t __count) noexcept
        : __owners(&__run), __n(__count)
    {
    }
    _Ep *__first() noexcept
    {
        return reinterpret_cast<_Ep *>(reinterpret_cast<char *>(this) +
                                       __offset);
    }
    static void *__run(__owners *__base, __request __what, const void *)
    {
        auto *__self = static_cast<__owners_array *>(__base);
        if (__what == __end_object)
            for (size_t __i = __self->__n; __i;)
                __v1::destroy_at(__self->__first() + --__i);
        else if (__what == __end_record)
            ::operator delete(static_cast<void *>(__self), __align);
        return nullptr;
    }
};

template <class> class weak_ptr;
template <class> class enable_shared_from_this;
// [util.smartptr.shared.general]/6: Y * is compatible with T *
template <class _Yp, class _Tp>
inline constexpr bool __is_compatible = __is_convertible(_Yp *, _Tp *);
template <class _Yp, class _Up, size_t __n>
inline constexpr bool __is_compatible<_Yp[__n], _Up[]> =
    __is_same(__remove_cv(_Yp), __remove_cv(_Up));
template <class _Tp, class _Yp>
inline constexpr bool __owns =
    __is_array(_Tp) ? __only_qualifies<_Yp, __remove_extent(_Tp)>
                    : __is_convertible(_Yp *, _Tp *);

template <class _Tp> class shared_ptr
{
  public:
    using element_type = __remove_extent(_Tp);
    using weak_type = weak_ptr<_Tp>;

  private:
    element_type *__p = nullptr;
    __owners *__o = nullptr;
    template <class> friend class shared_ptr;
    template <class> friend class weak_ptr;
    template <class _Dp, class _Up>
    friend _Dp *get_deleter(const shared_ptr<_Up> &) noexcept;

    // [util.smartptr.shared.const]/1: enables shared_from_this with p
    template <class _Yp, class _Base>
    void __enable(_Yp *__q, const enable_shared_from_this<_Base> *__e) noexcept
    {
        if (__e && __e->__w.expired())
            __e->__w = shared_ptr<_Base>(
                *this, const_cast<_Base *>(static_cast<const _Base *>(__q)));
    }
    void __enable(...) noexcept
    {
    }
    template <class _Yp, class _Dp, class _Al>
    void __own(_Yp __q, _Dp &__d, const _Al &__a)
    {
        using _Record = __owners_of<_Yp, _Dp, _Al>;
        struct __guard {
            _Yp &__q;
            _Dp &__d;
            bool __all = false;
            ~__guard()
            {
                if (!__all)
                    __d(__q);
            }
        } __g{__q, __d};
        if constexpr (__is_plain<_Al>) {
            __o = new _Record(__q, __d, __a);
        } else {
            typename allocator_traits<_Al>::template rebind_alloc<_Record> __b(
                __a);
            _Record *__r = __v1::__allocate(__b, 1);
            __o = ::new (static_cast<void *>(__r)) _Record(__q, __d, __a);
        }
        __g.__all = true;
    }

  public:
    constexpr shared_ptr() noexcept = default;
    constexpr shared_ptr(nullptr_t) noexcept
    {
    }
    // (for the library's own: takes one of the owners)
    shared_ptr(element_type *__q, __owners *__r, __nothing *) noexcept
        : __p(__q), __o(__r)
    {
    }
    template <class _Yp, enable_if_t<__owns<_Tp, _Yp>, int> = 0>
    explicit shared_ptr(_Yp *__q) : __p(__q)
    {
        static_assert(sizeof(_Yp) > 0,
                      "the type is complete [util.smartptr.shared.const]/3");
        if constexpr (__is_array(_Tp)) {
            default_delete<_Yp[]> __d;
            __own(__q, __d, allocator<char>());
        } else {
            default_delete<_Yp> __d;
            __own(__q, __d, allocator<char>());
            __enable(__q, __q);
        }
    }
    template <
        class _Yp, class _Dp,
        enable_if_t<__owns<_Tp, _Yp> && is_invocable_v<_Dp &, _Yp *&>, int> = 0>
    shared_ptr(_Yp *__q, _Dp __d) : __p(__q)
    {
        __own(__q, __d, allocator<char>());
        if constexpr (!__is_array(_Tp))
            __enable(__q, __q);
    }
    template <
        class _Yp, class _Dp, class _Al,
        enable_if_t<__owns<_Tp, _Yp> && is_invocable_v<_Dp &, _Yp *&>, int> = 0>
    shared_ptr(_Yp *__q, _Dp __d, _Al __a) : __p(__q)
    {
        __own(__q, __d, __a);
        if constexpr (!__is_array(_Tp))
            __enable(__q, __q);
    }
    template <class _Dp> shared_ptr(nullptr_t __q, _Dp __d)
    {
        __own(__q, __d, allocator<char>());
    }
    template <class _Dp, class _Al> shared_ptr(nullptr_t __q, _Dp __d, _Al __a)
    {
        __own(__q, __d, __a);
    }
    // [util.smartptr.shared.const]/14: shares r's owners, and is another address
    template <class _Yp>
    shared_ptr(const shared_ptr<_Yp> &__r, element_type *__q) noexcept
        : __p(__q), __o(__r.__o)
    {
        if (__o)
            __o->__share();
    }
    template <class _Yp>
    shared_ptr(shared_ptr<_Yp> &&__r, element_type *__q) noexcept
        : __p(__q), __o(__r.__o)
    {
        __r.__p = nullptr;
        __r.__o = nullptr;
    }
    shared_ptr(const shared_ptr &__r) noexcept : __p(__r.__p), __o(__r.__o)
    {
        if (__o)
            __o->__share();
    }
    shared_ptr(shared_ptr &&__r) noexcept : __p(__r.__p), __o(__r.__o)
    {
        __r.__p = nullptr;
        __r.__o = nullptr;
    }
    template <class _Yp, enable_if_t<__is_compatible<_Yp, _Tp>, int> = 0>
    shared_ptr(const shared_ptr<_Yp> &__r) noexcept : __p(__r.__p), __o(__r.__o)
    {
        if (__o)
            __o->__share();
    }
    template <class _Yp, enable_if_t<__is_compatible<_Yp, _Tp>, int> = 0>
    shared_ptr(shared_ptr<_Yp> &&__r) noexcept : __p(__r.__p), __o(__r.__o)
    {
        __r.__p = nullptr;
        __r.__o = nullptr;
    }
    template <class _Yp, enable_if_t<__is_compatible<_Yp, _Tp>, int> = 0>
    explicit shared_ptr(const weak_ptr<_Yp> &__r) : __p(__r.__p), __o(__r.__o)
    {
        if (!__o || !__o->__lock())
            __v1::__throw_bad_weak_ptr();
    }
    template <
        class _Yp, class _Dp,
        enable_if_t<__is_compatible<_Yp, _Tp> &&__is_convertible(
                        typename unique_ptr<_Yp, _Dp>::pointer, element_type *),
                    int> = 0>
    shared_ptr(unique_ptr<_Yp, _Dp> &&__r) : __p(__r.get())
    {
        if (!__r)
            return;
        auto __q = __r.get();
        if constexpr (__is_reference(_Dp)) {
            reference_wrapper<__remove_reference_t(_Dp)> __d(__r.get_deleter());
            __o =
                new __owners_of<decltype(__q), decltype(__d), allocator<char>>(
                    __q, __d, {});
        } else {
            __o = new __owners_of<decltype(__q), _Dp, allocator<char>>(
                __q, __r.get_deleter(), {});
        }
        __r.release();
        if constexpr (!__is_array(_Yp))
            __enable(__q, __q);
    }
    ~shared_ptr()
    {
        if (__o)
            __o->__unshare();
    }
    shared_ptr &operator=(const shared_ptr &__r) noexcept
    {
        shared_ptr(__r).swap(*this);
        return *this;
    }
    shared_ptr &operator=(shared_ptr &&__r) noexcept
    {
        shared_ptr(static_cast<shared_ptr &&>(__r)).swap(*this);
        return *this;
    }
    template <class _Yp, enable_if_t<__is_compatible<_Yp, _Tp>, int> = 0>
    shared_ptr &operator=(const shared_ptr<_Yp> &__r) noexcept
    {
        shared_ptr(__r).swap(*this);
        return *this;
    }
    template <class _Yp, enable_if_t<__is_compatible<_Yp, _Tp>, int> = 0>
    shared_ptr &operator=(shared_ptr<_Yp> &&__r) noexcept
    {
        shared_ptr(static_cast<shared_ptr<_Yp> &&>(__r)).swap(*this);
        return *this;
    }
    template <class _Yp, class _Dp,
              enable_if_t<__is_constructible(shared_ptr, unique_ptr<_Yp, _Dp>),
                          int> = 0>
    shared_ptr &operator=(unique_ptr<_Yp, _Dp> &&__r)
    {
        shared_ptr(static_cast<unique_ptr<_Yp, _Dp> &&>(__r)).swap(*this);
        return *this;
    }
    void swap(shared_ptr &__r) noexcept
    {
        element_type *__q = __p;
        __p = __r.__p;
        __r.__p = __q;
        __owners *__u = __o;
        __o = __r.__o;
        __r.__o = __u;
    }
    void reset() noexcept
    {
        shared_ptr().swap(*this);
    }
    template <class _Yp, class... _Args, enable_if_t<__owns<_Tp, _Yp>, int> = 0>
    void reset(_Yp *__q, _Args... __args)
    {
        shared_ptr(__q, static_cast<_Args &&>(__args)...).swap(*this);
    }
    element_type *get() const noexcept
    {
        return __p;
    }
    __add_lvalue_reference(element_type) operator*() const noexcept
    {
        return *__p;
    }
    element_type *operator->() const noexcept
    {
        return __p;
    }
    __add_lvalue_reference(element_type) operator[](ptrdiff_t __i) const
        __requires(__is_array(_Tp))
    {
        return __p[__i];
    }
    long use_count() const noexcept
    {
        return __o ? __atomic_load_n(&__o->__shared, __ATOMIC_RELAXED) : 0;
    }
#if __cplusplus < 202002L
    bool unique() const noexcept
    {
        return use_count() == 1;
    }
#endif
    explicit operator bool() const noexcept
    {
        return __p != nullptr;
    }
    template <class _Up>
    bool owner_before(const shared_ptr<_Up> &__r) const noexcept
    {
        return __o < __r.__o;
    }
    template <class _Up>
    bool owner_before(const weak_ptr<_Up> &__r) const noexcept
    {
        return __o < __r.__o;
    }
};
template <class _Tp> shared_ptr(weak_ptr<_Tp>) -> shared_ptr<_Tp>;
template <class _Tp, class _Dp>
shared_ptr(unique_ptr<_Tp, _Dp>) -> shared_ptr<_Tp>;
template <class _Tp>
inline constexpr bool __is_relocatable<shared_ptr<_Tp>> = true;

// [util.smartptr.weak]
template <class _Tp> class weak_ptr
{
  public:
    using element_type = __remove_extent(_Tp);

  private:
    element_type *__p = nullptr;
    __owners *__o = nullptr;
    template <class> friend class shared_ptr;
    template <class> friend class weak_ptr;

  public:
    constexpr weak_ptr() noexcept = default;
    weak_ptr(const weak_ptr &__r) noexcept : __p(__r.__p), __o(__r.__o)
    {
        if (__o)
            __o->__hold();
    }
    weak_ptr(weak_ptr &&__r) noexcept : __p(__r.__p), __o(__r.__o)
    {
        __r.__p = nullptr;
        __r.__o = nullptr;
    }
    template <class _Yp, enable_if_t<__is_compatible<_Yp, _Tp>, int> = 0>
    weak_ptr(const shared_ptr<_Yp> &__r) noexcept : __p(__r.__p), __o(__r.__o)
    {
        if (__o)
            __o->__hold();
    }
    // (the address of a base may need the object, which may be gone: asked of one that is there)
    template <class _Yp, enable_if_t<__is_compatible<_Yp, _Tp>, int> = 0>
    weak_ptr(const weak_ptr<_Yp> &__r) noexcept
        : __p(__r.lock().get()), __o(__r.__o)
    {
        if (__o)
            __o->__hold();
    }
    template <class _Yp, enable_if_t<__is_compatible<_Yp, _Tp>, int> = 0>
    weak_ptr(weak_ptr<_Yp> &&__r) noexcept : __p(__r.lock().get()), __o(__r.__o)
    {
        __r.__p = nullptr;
        __r.__o = nullptr;
    }
    ~weak_ptr()
    {
        if (__o)
            __o->__unhold();
    }
    weak_ptr &operator=(const weak_ptr &__r) noexcept
    {
        weak_ptr(__r).swap(*this);
        return *this;
    }
    weak_ptr &operator=(weak_ptr &&__r) noexcept
    {
        weak_ptr(static_cast<weak_ptr &&>(__r)).swap(*this);
        return *this;
    }
    template <class _Yp, enable_if_t<__is_compatible<_Yp, _Tp>, int> = 0>
    weak_ptr &operator=(const weak_ptr<_Yp> &__r) noexcept
    {
        weak_ptr(__r).swap(*this);
        return *this;
    }
    template <class _Yp, enable_if_t<__is_compatible<_Yp, _Tp>, int> = 0>
    weak_ptr &operator=(const shared_ptr<_Yp> &__r) noexcept
    {
        weak_ptr(__r).swap(*this);
        return *this;
    }
    void swap(weak_ptr &__r) noexcept
    {
        __v1::swap(__p, __r.__p);
        __v1::swap(__o, __r.__o);
    }
    void reset() noexcept
    {
        weak_ptr().swap(*this);
    }
    long use_count() const noexcept
    {
        return __o ? __atomic_load_n(&__o->__shared, __ATOMIC_RELAXED) : 0;
    }
    bool expired() const noexcept
    {
        return use_count() == 0;
    }
    shared_ptr<_Tp> lock() const noexcept
    {
        if (!__o || !__o->__lock())
            return shared_ptr<_Tp>();
        return shared_ptr<_Tp>(__p, __o, nullptr);
    }
    template <class _Up>
    bool owner_before(const shared_ptr<_Up> &__r) const noexcept
    {
        return __o < __r.__o;
    }
    template <class _Up>
    bool owner_before(const weak_ptr<_Up> &__r) const noexcept
    {
        return __o < __r.__o;
    }
};
template <class _Tp> weak_ptr(shared_ptr<_Tp>) -> weak_ptr<_Tp>;
template <class _Tp>
inline constexpr bool __is_relocatable<weak_ptr<_Tp>> = true;

template <class _Tp> class enable_shared_from_this
{
    mutable weak_ptr<_Tp> __w;
    template <class> friend class shared_ptr;

  protected:
    constexpr enable_shared_from_this() noexcept
    {
    }
    enable_shared_from_this(const enable_shared_from_this &) noexcept
    {
    }
    enable_shared_from_this &operator=(const enable_shared_from_this &) noexcept
    {
        return *this;
    }
    ~enable_shared_from_this()
    {
    }

  public:
    shared_ptr<_Tp> shared_from_this()
    {
        return shared_ptr<_Tp>(__w);
    }
    shared_ptr<const _Tp> shared_from_this() const
    {
        return shared_ptr<const _Tp>(__w);
    }
    weak_ptr<_Tp> weak_from_this() noexcept
    {
        return __w;
    }
    weak_ptr<const _Tp> weak_from_this() const noexcept
    {
        return __w;
    }
    // (what make_shared calls, which has no address of another type to ask)
    void __shared_by(const shared_ptr<_Tp> &__r) const noexcept
    {
        __w = __r;
    }
};
template <class _Tp, class _Base>
void __share_base(const shared_ptr<_Tp> *__s, _Base *__p,
                  const enable_shared_from_this<_Base> *__e) noexcept
{
    __e->__shared_by(shared_ptr<_Base>(*__s, __p));
}
inline void __share_base(...) noexcept
{
}

// [util.smartptr.shared.create]
template <class _Tp, class _Al, class... _Args>
enable_if_t<!__is_array(_Tp), shared_ptr<_Tp>>
allocate_shared(const _Al &__a, _Args &&...__args)
{
    using _Record = __owners_with<_Tp, _Al>;
    _Record *__r;
    if constexpr (__is_plain<_Al>) {
        __r = new _Record(__a, static_cast<_Args &&>(__args)...);
    } else {
        typename allocator_traits<_Al>::template rebind_alloc<_Record> __b(__a);
        __r = __v1::__allocate(__b, 1);
        struct __guard {
            decltype(__b) &__c;
            _Record *__q;
            ~__guard()
            {
                if (__q)
                    __v1::__deallocate(__c, __q, 1);
            }
        } __g{__b, __r};
        ::new (static_cast<void *>(__r))
            _Record(__a, static_cast<_Args &&>(__args)...);
        __g.__q = nullptr;
    }
    auto *__p = __builtin_addressof(__r->__v);
    shared_ptr<_Tp> __s(__p, __r, nullptr);
    if constexpr (__is_class(_Tp))
        __v1::__share_base(&__s, __p, __p);
    return __s;
}
template <class _Tp, class... _Args>
enable_if_t<!__is_array(_Tp), shared_ptr<_Tp>> make_shared(_Args &&...__args)
{
    return __v1::allocate_shared<_Tp>(allocator<char>(),
                                      static_cast<_Args &&>(__args)...);
}
#if __cplusplus >= 202002L
template <class _Tp, class... _Value>
shared_ptr<_Tp> __make_shared_array(size_t __n, const _Value &...__v)
{
    using _Ep = __remove_cv(__remove_extent(_Tp));
    using _Record = __owners_array<_Ep>;
    void *__raw =
        ::operator new(_Record::__offset + __n * sizeof(_Ep), _Record::__align);
    auto *__r = ::new (__raw) _Record(0);
    shared_ptr<_Tp> __s(__r->__first(), __r, nullptr);
    for (; __r->__n != __n; ++__r->__n)
        ::new (static_cast<void *>(__r->__first() + __r->__n)) _Ep(__v...);
    return __s;
}
template <class _Tp>
enable_if_t<__is_unbounded_array(_Tp), shared_ptr<_Tp>> make_shared(size_t __n)
{
    return __v1::__make_shared_array<_Tp>(__n);
}
template <class _Tp>
enable_if_t<__is_unbounded_array(_Tp), shared_ptr<_Tp>>
make_shared(size_t __n, const __remove_extent(_Tp) &__v)
{
    return __v1::__make_shared_array<_Tp>(__n, __v);
}
template <class _Tp>
enable_if_t<__is_bounded_array(_Tp), shared_ptr<_Tp>> make_shared()
{
    return __v1::__make_shared_array<_Tp>(__array_extent(_Tp, 0));
}
template <class _Tp>
enable_if_t<__is_bounded_array(_Tp), shared_ptr<_Tp>>
make_shared(const __remove_extent(_Tp) &__v)
{
    return __v1::__make_shared_array<_Tp>(__array_extent(_Tp, 0), __v);
}
#endif

// [util.smartptr.shared.cast]
#define _VXX_CAST(__cast)                                                      \
    template <class _Tp, class _Up>                                            \
    shared_ptr<_Tp> __cast##_pointer_cast(const shared_ptr<_Up> &__r) noexcept \
    {                                                                          \
        return shared_ptr<_Tp>(                                                \
            __r, __cast##_cast<typename shared_ptr<_Tp>::element_type *>(      \
                     __r.get()));                                              \
    }                                                                          \
    template <class _Tp, class _Up>                                            \
    shared_ptr<_Tp> __cast##_pointer_cast(shared_ptr<_Up> &&__r) noexcept      \
    {                                                                          \
        auto *__p = __cast##_cast<typename shared_ptr<_Tp>::element_type *>(   \
            __r.get());                                                        \
        return shared_ptr<_Tp>(static_cast<shared_ptr<_Up> &&>(__r), __p);     \
    }
_VXX_CAST(static)
_VXX_CAST(const)
_VXX_CAST(reinterpret)
#undef _VXX_CAST
#ifdef __cpp_rtti
template <class _Tp, class _Up>
shared_ptr<_Tp> dynamic_pointer_cast(const shared_ptr<_Up> &__r) noexcept
{
    if (auto *__p =
            dynamic_cast<typename shared_ptr<_Tp>::element_type *>(__r.get()))
        return shared_ptr<_Tp>(__r, __p);
    return shared_ptr<_Tp>();
}
template <class _Dp, class _Tp>
_Dp *get_deleter(const shared_ptr<_Tp> &__r) noexcept
{
    return __r.__o ? static_cast<_Dp *>(__r.__o->__act(
                         __r.__o, __owners::__find_deleter, &typeid(_Dp)))
                   : nullptr;
}
#endif

template <class _Tp, class _Up>
bool operator==(const shared_ptr<_Tp> &__x, const shared_ptr<_Up> &__y) noexcept
{
    return __x.get() == __y.get();
}
template <class _Tp>
bool operator==(const shared_ptr<_Tp> &__x, nullptr_t) noexcept
{
    return !__x;
}
#if __cplusplus >= 202002L
template <class _Tp, class _Up>
strong_ordering operator<=>(const shared_ptr<_Tp> &__x,
                            const shared_ptr<_Up> &__y) noexcept
{
    return compare_three_way()(__x.get(), __y.get());
}
template <class _Tp>
strong_ordering operator<=>(const shared_ptr<_Tp> &__x, nullptr_t) noexcept
{
    return compare_three_way()(
        __x.get(),
        static_cast<typename shared_ptr<_Tp>::element_type *>(nullptr));
}
#else
#define _VXX_COMPARE(__op)                                                     \
    template <class _Tp, class _Up>                                            \
    bool operator __op(const shared_ptr<_Tp> &__x,                             \
                       const shared_ptr<_Up> &__y) noexcept                    \
    {                                                                          \
        return __x.get() __op __y.get();                                       \
    }
_VXX_COMPARE(!=)
_VXX_COMPARE(<)
_VXX_COMPARE(>)
_VXX_COMPARE(<=)
_VXX_COMPARE(>=)
#undef _VXX_COMPARE
template <class _Tp>
bool operator==(nullptr_t, const shared_ptr<_Tp> &__x) noexcept
{
    return !__x;
}
template <class _Tp>
bool operator!=(const shared_ptr<_Tp> &__x, nullptr_t) noexcept
{
    return static_cast<bool>(__x);
}
template <class _Tp>
bool operator!=(nullptr_t, const shared_ptr<_Tp> &__x) noexcept
{
    return static_cast<bool>(__x);
}
#endif
template <class _Tp>
void swap(shared_ptr<_Tp> &__x, shared_ptr<_Tp> &__y) noexcept
{
    __x.swap(__y);
}
template <class _Tp> void swap(weak_ptr<_Tp> &__x, weak_ptr<_Tp> &__y) noexcept
{
    __x.swap(__y);
}
#if __cplusplus <= 202302L
// A shared_ptr as an atomic object [depr.util.smartptr.shared.atomic], until C++26.  It is two pointers, so a lock of its
// address guards it, in libv++.a: every order is then sequential consistency.  What a store ends, it ends without the lock.
void __shared_lock(const void *) noexcept;
void __shared_unlock(const void *) noexcept;

template <class _Tp> bool atomic_is_lock_free(const shared_ptr<_Tp> *) noexcept
{
    return false;
}
template <class _Tp>
shared_ptr<_Tp> atomic_load_explicit(const shared_ptr<_Tp> *__p,
                                     memory_order) noexcept
{
    __v1::__shared_lock(__p);
    shared_ptr<_Tp> __r(*__p);
    __v1::__shared_unlock(__p);
    return __r;
}
template <class _Tp>
shared_ptr<_Tp> atomic_load(const shared_ptr<_Tp> *__p) noexcept
{
    return __v1::atomic_load_explicit(__p, memory_order_seq_cst);
}
template <class _Tp>
shared_ptr<_Tp> atomic_exchange_explicit(shared_ptr<_Tp> *__p,
                                         shared_ptr<_Tp> __r,
                                         memory_order) noexcept
{
    __v1::__shared_lock(__p);
    __p->swap(__r);
    __v1::__shared_unlock(__p);
    return __r;
}
template <class _Tp>
shared_ptr<_Tp> atomic_exchange(shared_ptr<_Tp> *__p,
                                shared_ptr<_Tp> __r) noexcept
{
    return __v1::atomic_exchange_explicit(
        __p, static_cast<shared_ptr<_Tp> &&>(__r), memory_order_seq_cst);
}
template <class _Tp>
void atomic_store_explicit(shared_ptr<_Tp> *__p, shared_ptr<_Tp> __r,
                           memory_order __m) noexcept
{
    __v1::atomic_exchange_explicit(__p, static_cast<shared_ptr<_Tp> &&>(__r),
                                   __m);
}
template <class _Tp>
void atomic_store(shared_ptr<_Tp> *__p, shared_ptr<_Tp> __r) noexcept
{
    __v1::atomic_exchange_explicit(__p, static_cast<shared_ptr<_Tp> &&>(__r),
                                   memory_order_seq_cst);
}
// (equivalent: the same pointer, and the same owners)
template <class _Tp>
bool atomic_compare_exchange_strong_explicit(shared_ptr<_Tp> *__p,
                                             shared_ptr<_Tp> *__v,
                                             shared_ptr<_Tp> __w, memory_order,
                                             memory_order) noexcept
{
    shared_ptr<_Tp> __now;
    __v1::__shared_lock(__p);
    const bool __same = __p->get() == __v->get() && !__p->owner_before(*__v) &&
                        !__v->owner_before(*__p);
    if (__same)
        __p->swap(__w);
    else
        __now = *__p;
    __v1::__shared_unlock(__p);
    if (!__same)
        __v->swap(__now);
    return __same;
}
template <class _Tp>
bool atomic_compare_exchange_strong(shared_ptr<_Tp> *__p, shared_ptr<_Tp> *__v,
                                    shared_ptr<_Tp> __w) noexcept
{
    return __v1::atomic_compare_exchange_strong_explicit(
        __p, __v, static_cast<shared_ptr<_Tp> &&>(__w), memory_order_seq_cst,
        memory_order_seq_cst);
}
template <class _Tp>
bool atomic_compare_exchange_weak_explicit(shared_ptr<_Tp> *__p,
                                           shared_ptr<_Tp> *__v,
                                           shared_ptr<_Tp> __w,
                                           memory_order __m,
                                           memory_order __n) noexcept
{
    return __v1::atomic_compare_exchange_strong_explicit(
        __p, __v, static_cast<shared_ptr<_Tp> &&>(__w), __m, __n);
}
template <class _Tp>
bool atomic_compare_exchange_weak(shared_ptr<_Tp> *__p, shared_ptr<_Tp> *__v,
                                  shared_ptr<_Tp> __w) noexcept
{
    return __v1::atomic_compare_exchange_strong(
        __p, __v, static_cast<shared_ptr<_Tp> &&>(__w));
}
#endif
template <class _Tp> struct hash<shared_ptr<_Tp>> {
    size_t operator()(const shared_ptr<_Tp> &__x) const noexcept
    {
        return reinterpret_cast<size_t>(__x.get());
    }
};
// [util.smartptr.ownerless]
template <class _Tp = void> struct owner_less {
    template <class _Xp, class _Yp>
    bool operator()(const _Xp &__x, const _Yp &__y) const noexcept
    {
        return __x.owner_before(__y);
    }
};
template <> struct owner_less<void> {
    using is_transparent = void;
    template <class _Xp, class _Yp>
    bool operator()(const _Xp &__x, const _Yp &__y) const noexcept
    {
        return __x.owner_before(__y);
    }
};

// [util.smartptr.shared.io], [unique.ptr.io]
template <class _Ch, class _Tr, class _Tp>
basic_ostream<_Ch, _Tr> &operator<<(basic_ostream<_Ch, _Tr> &__o,
                                    const shared_ptr<_Tp> &__p)
{
    return __o << __p.get();
}
#if __cplusplus >= 202002L
template <class _Ch, class _Tr, class _Tp, class _Dp>
auto operator<<(basic_ostream<_Ch, _Tr> &__o, const unique_ptr<_Tp, _Dp> &__p)
    -> decltype(__o << __p.get())
{
    return __o << __p.get();
}
#endif

} // namespace __v1
} // namespace std

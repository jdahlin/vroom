// <atomic> [atomics.syn].
//
// One template has every form: __requires says which T has which operation.  The members are volatile, which an object
// that is not volatile can call too.
//
// Not here yet: atomic_ref, atomic<shared_ptr>.
#pragma once
#include <__v/base.h>

namespace std
{
inline namespace __v1
{

#if __cplusplus >= 202002L
enum class memory_order : int {
    relaxed = __ATOMIC_RELAXED,
    consume = __ATOMIC_CONSUME,
    acquire = __ATOMIC_ACQUIRE,
    release = __ATOMIC_RELEASE,
    acq_rel = __ATOMIC_ACQ_REL,
    seq_cst = __ATOMIC_SEQ_CST
};
inline constexpr memory_order memory_order_relaxed = memory_order::relaxed;
inline constexpr memory_order memory_order_consume = memory_order::consume;
inline constexpr memory_order memory_order_acquire = memory_order::acquire;
inline constexpr memory_order memory_order_release = memory_order::release;
inline constexpr memory_order memory_order_acq_rel = memory_order::acq_rel;
inline constexpr memory_order memory_order_seq_cst = memory_order::seq_cst;
#else
enum memory_order : int {
    memory_order_relaxed = __ATOMIC_RELAXED,
    memory_order_consume = __ATOMIC_CONSUME,
    memory_order_acquire = __ATOMIC_ACQUIRE,
    memory_order_release = __ATOMIC_RELEASE,
    memory_order_acq_rel = __ATOMIC_ACQ_REL,
    memory_order_seq_cst = __ATOMIC_SEQ_CST
};
#endif

template <class _Tp> _Tp kill_dependency(_Tp __y) noexcept
{
    return __y;
}
inline void atomic_thread_fence(memory_order __m) noexcept
{
    __atomic_thread_fence(static_cast<int>(__m));
}
inline void atomic_signal_fence(memory_order __m) noexcept
{
    __atomic_signal_fence(static_cast<int>(__m));
}

// the order of a load that a failed exchange is [atomics.types.operations]/20
constexpr int __failure_order(memory_order __m) noexcept
{
    const int __o = static_cast<int>(__m);
    return __o == __ATOMIC_ACQ_REL
               ? __ATOMIC_ACQUIRE
               : (__o == __ATOMIC_RELEASE ? __ATOMIC_RELAXED : __o);
}
// [atomics.wait], in libv++.a: waits while the n bytes at p are those at old
void __wait_while(const volatile void *__p, const void *__old,
                  size_t __n) noexcept;
void __wake(const volatile void *__p, bool __all) noexcept;

// a lock-free object has the alignment of its size
constexpr size_t __atomic_alignment(size_t __size, size_t __align) noexcept
{
    return __size <= 16 && !(__size & (__size - 1)) && __size > __align
               ? __size
               : __align;
}

template <class _Tp> struct atomic {
    static_assert(__is_trivially_copyable(_Tp),
                  "an atomic is of a trivially copyable type "
                  "[atomics.types.generic]/1");

  private:
    alignas(__v1::__atomic_alignment(sizeof(_Tp), alignof(_Tp))) _Tp __v;
    static constexpr bool __number =
        __is_integral(_Tp) && !__is_same(_Tp, bool);
    static constexpr bool __object_pointer =
        __is_pointer(_Tp) && __is_object(__remove_pointer(_Tp));
    static constexpr bool __adds = __number || __object_pointer
#if __cplusplus >= 202002L
                                   || __is_floating_point(_Tp)
#endif
        ;
    using _Diff = conditional_t<__is_pointer(_Tp), ptrdiff_t, _Tp>;
    // (the builtin adds bytes to a pointer)
    static constexpr _Diff __scaled(_Diff __d) noexcept
    {
        if constexpr (__object_pointer)
            return __d * static_cast<ptrdiff_t>(sizeof(__remove_pointer(_Tp)));
        else
            return __d;
    }

  public:
    using value_type = _Tp;
    using difference_type = _Diff;
    static constexpr bool is_always_lock_free =
        __atomic_always_lock_free(sizeof(_Tp), nullptr);

#if __cplusplus >= 202002L
    constexpr atomic() noexcept(__is_nothrow_constructible(_Tp)) : __v()
    {
    }
#else
    atomic() noexcept = default;
#endif
    constexpr atomic(_Tp __x) noexcept : __v(__x)
    {
    }
    atomic(const atomic &) = delete;
    atomic &operator=(const atomic &) = delete;
    atomic &operator=(const atomic &) volatile = delete;

    bool is_lock_free() const volatile noexcept
    {
        return __atomic_is_lock_free(sizeof(_Tp), &__v);
    }
    void store(_Tp __x,
               memory_order __m = memory_order_seq_cst) volatile noexcept
    {
        if constexpr (__is_scalar(_Tp) && !__is_member_pointer(_Tp))
            __atomic_store_n(&__v, __x, static_cast<int>(__m));
        else
            __atomic_store(&__v, __builtin_addressof(__x),
                           static_cast<int>(__m));
    }
    _Tp load(memory_order __m = memory_order_seq_cst) const volatile noexcept
    {
        if constexpr (__is_scalar(_Tp) && !__is_member_pointer(_Tp)) {
            return __atomic_load_n(&__v, static_cast<int>(__m));
        } else {
            alignas(_Tp) unsigned char __b[sizeof(_Tp)];
            _Tp *__p = reinterpret_cast<_Tp *>(__b);
            __atomic_load(&__v, __p, static_cast<int>(__m));
            return *__p;
        }
    }
    operator _Tp() const volatile noexcept
    {
        return load();
    }
    // (two, since the deleted ones are as good for an object that is not volatile)
    _Tp operator=(_Tp __x) noexcept
    {
        store(__x);
        return __x;
    }
    _Tp operator=(_Tp __x) volatile noexcept
    {
        store(__x);
        return __x;
    }
    _Tp exchange(_Tp __x,
                 memory_order __m = memory_order_seq_cst) volatile noexcept
    {
        if constexpr (__is_scalar(_Tp) && !__is_member_pointer(_Tp)) {
            return __atomic_exchange_n(&__v, __x, static_cast<int>(__m));
        } else {
            __atomic_exchange(&__v, __builtin_addressof(__x),
                              __builtin_addressof(__x), static_cast<int>(__m));
            return __x;
        }
    }
    bool compare_exchange_weak(_Tp &__old, _Tp __x, memory_order __m,
                               memory_order __f) volatile noexcept
    {
        return __atomic_compare_exchange(
            &__v, __builtin_addressof(__old), __builtin_addressof(__x), true,
            static_cast<int>(__m), static_cast<int>(__f));
    }
    bool compare_exchange_strong(_Tp &__old, _Tp __x, memory_order __m,
                                 memory_order __f) volatile noexcept
    {
        return __atomic_compare_exchange(
            &__v, __builtin_addressof(__old), __builtin_addressof(__x), false,
            static_cast<int>(__m), static_cast<int>(__f));
    }
    bool compare_exchange_weak(
        _Tp &__old, _Tp __x,
        memory_order __m = memory_order_seq_cst) volatile noexcept
    {
        return __atomic_compare_exchange(
            &__v, __builtin_addressof(__old), __builtin_addressof(__x), true,
            static_cast<int>(__m), __v1::__failure_order(__m));
    }
    bool compare_exchange_strong(
        _Tp &__old, _Tp __x,
        memory_order __m = memory_order_seq_cst) volatile noexcept
    {
        return __atomic_compare_exchange(
            &__v, __builtin_addressof(__old), __builtin_addressof(__x), false,
            static_cast<int>(__m), __v1::__failure_order(__m));
    }

    // [atomics.types.int], [atomics.types.float], [atomics.types.pointer]
    _Tp fetch_add(_Diff __d,
                  memory_order __m = memory_order_seq_cst) volatile noexcept
        __requires(__adds)
    {
        return __atomic_fetch_add(&__v, __scaled(__d), static_cast<int>(__m));
    }
    _Tp fetch_sub(_Diff __d,
                  memory_order __m = memory_order_seq_cst) volatile noexcept
        __requires(__adds)
    {
        return __atomic_fetch_sub(&__v, __scaled(__d), static_cast<int>(__m));
    }
    _Tp operator+=(_Diff __d) volatile noexcept __requires(__adds)
    {
        return static_cast<_Tp>(fetch_add(__d) + __d);
    }
    _Tp operator-=(_Diff __d) volatile noexcept __requires(__adds)
    {
        return static_cast<_Tp>(fetch_sub(__d) - __d);
    }
    _Tp operator++() volatile noexcept __requires(__number || __object_pointer)
    {
        return static_cast<_Tp>(fetch_add(1) + 1);
    }
    _Tp operator++(int) volatile noexcept
        __requires(__number || __object_pointer)
    {
        return fetch_add(1);
    }
    _Tp operator--() volatile noexcept __requires(__number || __object_pointer)
    {
        return static_cast<_Tp>(fetch_sub(1) - 1);
    }
    _Tp operator--(int) volatile noexcept
        __requires(__number || __object_pointer)
    {
        return fetch_sub(1);
    }
#define _VXX_BITS(__name, __op)                                                \
    _Tp fetch_##__name(                                                        \
        _Tp __x,                                                               \
        memory_order __m =                                                     \
            memory_order_seq_cst) volatile noexcept __requires(__number)       \
    {                                                                          \
        return __atomic_fetch_##__name(&__v, __x, static_cast<int>(__m));      \
    }                                                                          \
    _Tp operator __op## = (_Tp __x) volatile noexcept __requires(__number)     \
    {                                                                          \
        return static_cast<_Tp>(fetch_##__name(__x) __op __x);                 \
    }
    _VXX_BITS(and, &)
    _VXX_BITS(or, |)
    _VXX_BITS(xor, ^)
#undef _VXX_BITS

#if __cplusplus >= 202002L
    void wait(_Tp __old, memory_order __m = memory_order_seq_cst) const
        volatile noexcept
    {
        for (;;) {
            _Tp __x = load(__m);
            if (__builtin_memcmp(__builtin_addressof(__x),
                                 __builtin_addressof(__old), sizeof(_Tp)))
                return;
            __v1::__wait_while(&__v, __builtin_addressof(__old), sizeof(_Tp));
        }
    }
    void notify_one() volatile noexcept
    {
        __v1::__wake(&__v, false);
    }
    void notify_all() volatile noexcept
    {
        __v1::__wake(&__v, true);
    }
#endif
};
template <class _Tp> atomic(_Tp) -> atomic<_Tp>;

// [atomics.nonmembers]
#define _VXX_FREE(_Result, __name, __call, ...)                                \
    template <class _Tp>                                                       \
    _Result __name(volatile atomic<_Tp> *__p _VXX_EXTRA __VA_ARGS__) noexcept  \
    {                                                                          \
        return __p->__call;                                                    \
    }
template <class _Tp> using __atomic_value = typename atomic<_Tp>::value_type;
template <class _Tp>
using __atomic_difference = typename atomic<_Tp>::difference_type;
template <class _Tp>
bool atomic_is_lock_free(const volatile atomic<_Tp> *__p) noexcept
{
    return __p->is_lock_free();
}
template <class _Tp> _Tp atomic_load(const volatile atomic<_Tp> *__p) noexcept
{
    return __p->load();
}
template <class _Tp>
_Tp atomic_load_explicit(const volatile atomic<_Tp> *__p,
                         memory_order __m) noexcept
{
    return __p->load(__m);
}
#define _VXX_EXTRA ,
_VXX_FREE(void, atomic_store, store(__x), __atomic_value<_Tp> __x)
_VXX_FREE(void, atomic_store_explicit, store(__x, __m), __atomic_value<_Tp> __x,
          memory_order __m)
_VXX_FREE(void, atomic_init, store(__x, memory_order_relaxed),
          __atomic_value<_Tp> __x)
_VXX_FREE(_Tp, atomic_exchange, exchange(__x), __atomic_value<_Tp> __x)
_VXX_FREE(_Tp, atomic_exchange_explicit, exchange(__x, __m),
          __atomic_value<_Tp> __x, memory_order __m)
#define _VXX_CAS(__kind)                                                       \
    _VXX_FREE(bool, atomic_compare_exchange_##__kind,                          \
              compare_exchange_##__kind(*__old, __x),                          \
              __atomic_value<_Tp> *__old, __atomic_value<_Tp> __x)             \
    _VXX_FREE(bool, atomic_compare_exchange_##__kind##_explicit,               \
              compare_exchange_##__kind(*__old, __x, __m, __f),                \
              __atomic_value<_Tp> *__old, __atomic_value<_Tp> __x,             \
              memory_order __m, memory_order __f)
_VXX_CAS(weak)
_VXX_CAS(strong)
#undef _VXX_CAS
#define _VXX_FETCH(__name, _Arg)                                               \
    _VXX_FREE(_Tp, atomic_fetch_##__name, fetch_##__name(__x), _Arg<_Tp> __x)  \
    _VXX_FREE(_Tp, atomic_fetch_##__name##_explicit, fetch_##__name(__x, __m), \
              _Arg<_Tp> __x, memory_order __m)
_VXX_FETCH(add, __atomic_difference)
_VXX_FETCH(sub, __atomic_difference)
_VXX_FETCH(and, __atomic_value)
_VXX_FETCH(or, __atomic_value)
_VXX_FETCH(xor, __atomic_value)
#undef _VXX_FETCH
#if __cplusplus >= 202002L
template <class _Tp>
void atomic_wait(const volatile atomic<_Tp> *__p,
                 __atomic_value<_Tp> __x) noexcept
{
    __p->wait(__x);
}
template <class _Tp>
void atomic_wait_explicit(const volatile atomic<_Tp> *__p,
                          __atomic_value<_Tp> __x, memory_order __m) noexcept
{
    __p->wait(__x, __m);
}
template <class _Tp> void atomic_notify_one(volatile atomic<_Tp> *__p) noexcept
{
    __p->notify_one();
}
template <class _Tp> void atomic_notify_all(volatile atomic<_Tp> *__p) noexcept
{
    __p->notify_all();
}
#endif
#undef _VXX_FREE
#undef _VXX_EXTRA

// [atomics.flag]
struct atomic_flag {
    bool __v;
#if __cplusplus >= 202002L
    constexpr atomic_flag() noexcept : __v(false)
    {
    }
#else
    atomic_flag() noexcept = default;
#endif
    constexpr atomic_flag(bool __b) noexcept : __v(__b) // (ATOMIC_FLAG_INIT)
    {
    }
    atomic_flag(const atomic_flag &) = delete;
    atomic_flag &operator=(const atomic_flag &) = delete;
    atomic_flag &operator=(const atomic_flag &) volatile = delete;
    bool test_and_set(memory_order __m = memory_order_seq_cst) volatile noexcept
    {
        return __atomic_exchange_n(&__v, true, static_cast<int>(__m));
    }
    void clear(memory_order __m = memory_order_seq_cst) volatile noexcept
    {
        __atomic_store_n(&__v, false, static_cast<int>(__m));
    }
#if __cplusplus >= 202002L
    bool test(memory_order __m = memory_order_seq_cst) const volatile noexcept
    {
        return __atomic_load_n(&__v, static_cast<int>(__m));
    }
    void wait(bool __old, memory_order __m = memory_order_seq_cst) const
        volatile noexcept
    {
        while (test(__m) == __old)
            __v1::__wait_while(&__v, &__old, 1);
    }
    void notify_one() volatile noexcept
    {
        __v1::__wake(&__v, false);
    }
    void notify_all() volatile noexcept
    {
        __v1::__wake(&__v, true);
    }
#endif
};
inline bool atomic_flag_test_and_set(volatile atomic_flag *__p) noexcept
{
    return __p->test_and_set();
}
inline bool atomic_flag_test_and_set_explicit(volatile atomic_flag *__p,
                                              memory_order __m) noexcept
{
    return __p->test_and_set(__m);
}
inline void atomic_flag_clear(volatile atomic_flag *__p) noexcept
{
    __p->clear();
}
inline void atomic_flag_clear_explicit(volatile atomic_flag *__p,
                                       memory_order __m) noexcept
{
    __p->clear(__m);
}
#if __cplusplus >= 202002L
inline bool atomic_flag_test(const volatile atomic_flag *__p) noexcept
{
    return __p->test();
}
inline bool atomic_flag_test_explicit(const volatile atomic_flag *__p,
                                      memory_order __m) noexcept
{
    return __p->test(__m);
}
#endif

// [atomics.alias]
#define _VXX_ALIAS(__name, ...) using atomic_##__name = atomic<__VA_ARGS__>;
_VXX_ALIAS(bool, bool)
_VXX_ALIAS(char, char)
_VXX_ALIAS(schar, signed char)
_VXX_ALIAS(uchar, unsigned char)
_VXX_ALIAS(short, short)
_VXX_ALIAS(ushort, unsigned short)
_VXX_ALIAS(int, int)
_VXX_ALIAS(uint, unsigned)
_VXX_ALIAS(long, long)
_VXX_ALIAS(ulong, unsigned long)
_VXX_ALIAS(llong, long long)
_VXX_ALIAS(ullong, unsigned long long)
#if __cplusplus >= 202002L
_VXX_ALIAS(char8_t, char8_t)
#endif
_VXX_ALIAS(char16_t, char16_t)
_VXX_ALIAS(char32_t, char32_t)
_VXX_ALIAS(wchar_t, wchar_t)
_VXX_ALIAS(int8_t, __INT8_TYPE__)
_VXX_ALIAS(uint8_t, __UINT8_TYPE__)
_VXX_ALIAS(int16_t, __INT16_TYPE__)
_VXX_ALIAS(uint16_t, __UINT16_TYPE__)
_VXX_ALIAS(int32_t, __INT32_TYPE__)
_VXX_ALIAS(uint32_t, __UINT32_TYPE__)
_VXX_ALIAS(int64_t, __INT64_TYPE__)
_VXX_ALIAS(uint64_t, __UINT64_TYPE__)
_VXX_ALIAS(int_least8_t, __INT_LEAST8_TYPE__)
_VXX_ALIAS(uint_least8_t, __UINT_LEAST8_TYPE__)
_VXX_ALIAS(int_least16_t, __INT_LEAST16_TYPE__)
_VXX_ALIAS(uint_least16_t, __UINT_LEAST16_TYPE__)
_VXX_ALIAS(int_least32_t, __INT_LEAST32_TYPE__)
_VXX_ALIAS(uint_least32_t, __UINT_LEAST32_TYPE__)
_VXX_ALIAS(int_least64_t, __INT_LEAST64_TYPE__)
_VXX_ALIAS(uint_least64_t, __UINT_LEAST64_TYPE__)
_VXX_ALIAS(int_fast8_t, __INT_FAST8_TYPE__)
_VXX_ALIAS(uint_fast8_t, __UINT_FAST8_TYPE__)
_VXX_ALIAS(int_fast16_t, __INT_FAST16_TYPE__)
_VXX_ALIAS(uint_fast16_t, __UINT_FAST16_TYPE__)
_VXX_ALIAS(int_fast32_t, __INT_FAST32_TYPE__)
_VXX_ALIAS(uint_fast32_t, __UINT_FAST32_TYPE__)
_VXX_ALIAS(int_fast64_t, __INT_FAST64_TYPE__)
_VXX_ALIAS(uint_fast64_t, __UINT_FAST64_TYPE__)
_VXX_ALIAS(intptr_t, __INTPTR_TYPE__)
_VXX_ALIAS(uintptr_t, __UINTPTR_TYPE__)
_VXX_ALIAS(size_t, size_t)
_VXX_ALIAS(ptrdiff_t, ptrdiff_t)
_VXX_ALIAS(intmax_t, __INTMAX_TYPE__)
_VXX_ALIAS(uintmax_t, __UINTMAX_TYPE__)
#if __cplusplus >= 202002L
_VXX_ALIAS(signed_lock_free, int)
_VXX_ALIAS(unsigned_lock_free, unsigned)
#endif
#undef _VXX_ALIAS

} // namespace __v1
} // namespace std

#define ATOMIC_VAR_INIT(__v) {__v}
#define ATOMIC_FLAG_INIT {false}
#define ATOMIC_BOOL_LOCK_FREE 2
#define ATOMIC_CHAR_LOCK_FREE 2
#define ATOMIC_CHAR8_T_LOCK_FREE 2
#define ATOMIC_CHAR16_T_LOCK_FREE 2
#define ATOMIC_CHAR32_T_LOCK_FREE 2
#define ATOMIC_WCHAR_T_LOCK_FREE 2
#define ATOMIC_SHORT_LOCK_FREE 2
#define ATOMIC_INT_LOCK_FREE 2
#define ATOMIC_LONG_LOCK_FREE 2
#define ATOMIC_LLONG_LOCK_FREE 2
#define ATOMIC_POINTER_LOCK_FREE 2

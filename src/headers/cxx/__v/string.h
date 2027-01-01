// <string> [string.syn].
//
// An address, a length, and either the size of the storage or the characters themselves, up to 15 chars.  The address is
// always right, so a read never asks which.  The members that are not a few instructions are one text in libv++.a for
// char and wchar_t.
//
// Not here yet: the members for ranges (C++23).
#pragma once
#include <__v/memory.h>
#include <__v/string_view.h>

namespace std
{
inline namespace __v1
{

template <class _Ch, class _Tr = char_traits<_Ch>, class _Al = allocator<_Ch>>
class basic_string
{
    static_assert(
        __is_same(typename _Al::value_type, _Ch),
        "the allocator is for another type [container.alloc.reqmts]/5");
    static constexpr size_t __room =
        16 / sizeof(_Ch) - 1; // of the characters inside, without the zero

    _Ch *__p;
    size_t __n;
    union {
        size_t __capacity; // without the zero
        _Ch __small[__room + 1];
    };
    [[__no_unique_address__]] _Al __a;

    using _View = basic_string_view<_Ch, _Tr>;
    template <class _Tp>
    using __if_view =
        enable_if_t<__is_convertible(const _Tp &, _View) &&
                        !__is_convertible(const _Tp &, const _Ch *),
                    int>;

  public:
    using traits_type = _Tr;
    using value_type = _Ch;
    using allocator_type = _Al;
    using size_type = size_t;
    using difference_type = ptrdiff_t;
    using pointer = typename allocator_traits<_Al>::pointer;
    using const_pointer = typename allocator_traits<_Al>::const_pointer;
    using reference = _Ch &;
    using const_reference = const _Ch &;
    using iterator = _Ch *;
    using const_iterator = const _Ch *;
    using reverse_iterator = __v1::reverse_iterator<_Ch *>;
    using const_reverse_iterator = __v1::reverse_iterator<const _Ch *>;
    static constexpr size_t npos = static_cast<size_t>(-1);

    // [string.cons]
    _VXX_CONSTEXPR20 basic_string() noexcept(noexcept(_Al())) : __n(0), __a()
    {
        __start();
    }
    _VXX_CONSTEXPR20 explicit basic_string(const _Al &__al) noexcept
        : __n(0), __a(__al)
    {
        __start();
    }
    _VXX_CONSTEXPR20 basic_string(const _Ch *__s, const _Al &__al = _Al())
        : __a(__al)
    {
        __init(__s, _Tr::length(__s));
    }
#if __cplusplus > 202002L
    basic_string(nullptr_t) = delete;
#endif
    _VXX_CONSTEXPR20 basic_string(const _Ch *__s, size_t __k,
                                  const _Al &__al = _Al())
        : __a(__al)
    {
        __init(__s, __k);
    }
    _VXX_CONSTEXPR20 basic_string(size_t __k, _Ch __c, const _Al &__al = _Al())
        : __a(__al)
    {
        __make_room(__k);
        _Tr::assign(__p, __k, __c);
    }
    _VXX_CONSTEXPR20 basic_string(const basic_string &__s)
        : __a(allocator_traits<_Al>::select_on_container_copy_construction(
              __s.__a))
    {
        __init(__s.__p, __s.__n);
    }
    _VXX_CONSTEXPR20 basic_string(const basic_string &__s,
                                  const __type_identity_t<_Al> &__al)
        : __a(__al)
    {
        __init(__s.__p, __s.__n);
    }
    _VXX_CONSTEXPR20 basic_string(basic_string &&__s) noexcept
        : __a(static_cast<_Al &&>(__s.__a))
    {
        __take(__s);
    }
    _VXX_CONSTEXPR20 basic_string(basic_string &&__s,
                                  const __type_identity_t<_Al> &__al)
        : __a(__al)
    {
        if (__a == __s.__a)
            __take(__s);
        else
            __init(__s.__p, __s.__n);
    }
    _VXX_CONSTEXPR20 basic_string(const basic_string &__s, size_t __i,
                                  const _Al &__al = _Al())
        : __a(__al)
    {
        const _View __v = _View(__s).substr(__i);
        __init(__v.data(), __v.size());
    }
    _VXX_CONSTEXPR20 basic_string(const basic_string &__s, size_t __i,
                                  size_t __k, const _Al &__al = _Al())
        : __a(__al)
    {
        const _View __v = _View(__s).substr(__i, __k);
        __init(__v.data(), __v.size());
    }
    template <class _It, __if_iterator<_It> = 0>
    _VXX_CONSTEXPR20 basic_string(_It __f, _It __l, const _Al &__al = _Al())
        : __n(0), __a(__al)
    {
        if constexpr (__is_same(_It, _Ch *) || __is_same(_It, const _Ch *)) {
            __init(__f, static_cast<size_t>(__l - __f));
        } else {
            __start();
            __undo_storage __u{this};
            if constexpr (__is_forward<_It>)
                reserve(static_cast<size_t>(__v1::distance(__f, __l)));
            for (; __f != __l; ++__f)
                push_back(static_cast<_Ch>(*__f));
            __u.__of = nullptr;
        }
    }
    _VXX_CONSTEXPR20 basic_string(initializer_list<_Ch> __l,
                                  const _Al &__al = _Al())
        : __a(__al)
    {
        __init(__l.begin(), __l.size());
    }
    template <class _Tp, __if_view<_Tp> = 0>
    _VXX_CONSTEXPR20 explicit basic_string(const _Tp &__t,
                                           const _Al &__al = _Al())
        : __a(__al)
    {
        const _View __v = __t;
        __init(__v.data(), __v.size());
    }
    template <class _Tp,
              enable_if_t<__is_convertible(const _Tp &, _View), int> = 0>
    _VXX_CONSTEXPR20 basic_string(const _Tp &__t, size_t __i, size_t __k,
                                  const _Al &__al = _Al())
        : __a(__al)
    {
        const _View __v = _View(__t).substr(__i, __k);
        __init(__v.data(), __v.size());
    }
    _VXX_CONSTEXPR20 ~basic_string()
    {
        if (!__is_small())
            __v1::__deallocate(__a, __p, __capacity + 1);
    }

    _VXX_CONSTEXPR20 basic_string &operator=(const basic_string &__s)
    {
        if (this == &__s)
            return *this;
        if constexpr (allocator_traits<
                          _Al>::propagate_on_container_copy_assignment::value) {
            if (!(__a == __s.__a))
                __reset();
            __a = __s.__a;
        }
        return assign(__s.__p, __s.__n);
    }
    _VXX_CONSTEXPR20 basic_string &operator=(basic_string &&__s) noexcept(
        __moves_allocator<_Al> || allocator_traits<_Al>::is_always_equal::value)
    {
        if (this == &__s)
            return *this;
        if constexpr (!__moves_allocator<_Al>)
            if (!(__a == __s.__a))
                return assign(__s.__p, __s.__n);
        if (!__is_small())
            __v1::__deallocate(__a, __p, __capacity + 1);
        if constexpr (__moves_allocator<_Al>)
            __a = static_cast<_Al &&>(__s.__a);
        __take(__s);
        return *this;
    }
    template <class _Tp, __if_view<_Tp> = 0>
    _VXX_CONSTEXPR20 basic_string &operator=(const _Tp &__t)
    {
        return assign(__t);
    }
    _VXX_CONSTEXPR20 basic_string &operator=(const _Ch *__s)
    {
        return assign(__s, _Tr::length(__s));
    }
#if __cplusplus > 202002L
    basic_string &operator=(nullptr_t) = delete;
#endif
    _VXX_CONSTEXPR20 basic_string &operator=(_Ch __c)
    {
        return assign(&__c, 1);
    }
    _VXX_CONSTEXPR20 basic_string &operator=(initializer_list<_Ch> __l)
    {
        return assign(__l.begin(), __l.size());
    }

    _VXX_CONSTEXPR20 _Ch *begin() noexcept
    {
        return __p;
    }
    _VXX_CONSTEXPR20 const _Ch *begin() const noexcept
    {
        return __p;
    }
    _VXX_CONSTEXPR20 _Ch *end() noexcept
    {
        return __p + __n;
    }
    _VXX_CONSTEXPR20 const _Ch *end() const noexcept
    {
        return __p + __n;
    }
    _VXX_CONSTEXPR20 const _Ch *cbegin() const noexcept
    {
        return __p;
    }
    _VXX_CONSTEXPR20 const _Ch *cend() const noexcept
    {
        return __p + __n;
    }
    _VXX_CONSTEXPR20 reverse_iterator rbegin() noexcept
    {
        return reverse_iterator(__p + __n);
    }
    _VXX_CONSTEXPR20 const_reverse_iterator rbegin() const noexcept
    {
        return const_reverse_iterator(__p + __n);
    }
    _VXX_CONSTEXPR20 reverse_iterator rend() noexcept
    {
        return reverse_iterator(__p);
    }
    _VXX_CONSTEXPR20 const_reverse_iterator rend() const noexcept
    {
        return const_reverse_iterator(__p);
    }
    _VXX_CONSTEXPR20 const_reverse_iterator crbegin() const noexcept
    {
        return const_reverse_iterator(__p + __n);
    }
    _VXX_CONSTEXPR20 const_reverse_iterator crend() const noexcept
    {
        return const_reverse_iterator(__p);
    }

    // [string.capacity]
    _VXX_CONSTEXPR20 size_t size() const noexcept
    {
        return __n;
    }
    _VXX_CONSTEXPR20 size_t length() const noexcept
    {
        return __n;
    }
    _VXX_CONSTEXPR20 size_t max_size() const noexcept
    {
        return static_cast<size_t>(-1) / 2 / sizeof(_Ch) - 1;
    }
    _VXX_CONSTEXPR20 size_t capacity() const noexcept
    {
        return __is_small() ? __room : __capacity;
    }
    [[nodiscard]] _VXX_CONSTEXPR20 bool empty() const noexcept
    {
        return !__n;
    }
    _VXX_CONSTEXPR20 void clear() noexcept
    {
        __set_size(0);
    }
    _VXX_CONSTEXPR20 void resize(size_t __k, _Ch __c)
    {
        if (__k > __n)
            append(__k - __n, __c);
        else
            __set_size(__k);
    }
    _VXX_CONSTEXPR20 void resize(size_t __k)
    {
        resize(__k, _Ch());
    }
    _VXX_CONSTEXPR20 void reserve(size_t __k)
    {
        if (__k > capacity())
            __move_to(__k);
    }
#if __cplusplus < 202402L
    _VXX_CONSTEXPR20 void reserve()
    {
        shrink_to_fit();
    }
#endif
    _VXX_CONSTEXPR20 void shrink_to_fit()
    {
        if (!__is_small() && __n != __capacity)
            __move_to(__n);
    }
#if __cplusplus > 202002L
    template <class _Fn>
    constexpr void resize_and_overwrite(size_t __k, _Fn __f)
    {
        reserve(__k);
        __set_size(static_cast<size_t>(static_cast<_Fn &&>(__f)(__p, __k)));
    }
#endif

    _VXX_CONSTEXPR20 _Ch &operator[](size_t __i) noexcept
    {
        return __p[__i];
    }
    _VXX_CONSTEXPR20 const _Ch &operator[](size_t __i) const noexcept
    {
        return __p[__i];
    }
    _VXX_CONSTEXPR20 _Ch &at(size_t __i)
    {
        if (__i >= __n)
            __v1::__throw_out_of_range("string::at");
        return __p[__i];
    }
    _VXX_CONSTEXPR20 const _Ch &at(size_t __i) const
    {
        if (__i >= __n)
            __v1::__throw_out_of_range("string::at");
        return __p[__i];
    }
    _VXX_CONSTEXPR20 _Ch &front() noexcept
    {
        return *__p;
    }
    _VXX_CONSTEXPR20 const _Ch &front() const noexcept
    {
        return *__p;
    }
    _VXX_CONSTEXPR20 _Ch &back() noexcept
    {
        return __p[__n - 1];
    }
    _VXX_CONSTEXPR20 const _Ch &back() const noexcept
    {
        return __p[__n - 1];
    }
    _VXX_CONSTEXPR20 const _Ch *c_str() const noexcept
    {
        return __p;
    }
    _VXX_CONSTEXPR20 const _Ch *data() const noexcept
    {
        return __p;
    }
    _VXX_CONSTEXPR20 _Ch *data() noexcept
    {
        return __p;
    }
    _VXX_CONSTEXPR20 operator basic_string_view<_Ch, _Tr>() const noexcept
    {
        return _View(__p, __n);
    }
    _VXX_CONSTEXPR20 _Al get_allocator() const noexcept
    {
        return __a;
    }

    // [string.modifiers]: all but push_back come down to __put, which writes k characters over d at i
    _VXX_CONSTEXPR20 void push_back(_Ch __c)
    {
        if (__n == capacity())
            __move_to(__larger(1));
        __p[__n] = __c;
        __set_size(__n + 1);
    }
    _VXX_CONSTEXPR20 void pop_back() noexcept
    {
        __set_size(__n - 1);
    }
    _VXX_CONSTEXPR20 basic_string &operator+=(const basic_string &__s)
    {
        return append(__s.__p, __s.__n);
    }
    _VXX_CONSTEXPR20 basic_string &operator+=(const _Ch *__s)
    {
        return append(__s, _Tr::length(__s));
    }
    _VXX_CONSTEXPR20 basic_string &operator+=(_Ch __c)
    {
        push_back(__c);
        return *this;
    }
    _VXX_CONSTEXPR20 basic_string &operator+=(initializer_list<_Ch> __l)
    {
        return append(__l.begin(), __l.size());
    }
    template <class _Tp, __if_view<_Tp> = 0>
    _VXX_CONSTEXPR20 basic_string &operator+=(const _Tp &__t)
    {
        return append(__t);
    }

    _VXX_CONSTEXPR20 basic_string &append(const _Ch *__s, size_t __k)
    {
        // (the characters may be ours: those that are there do not move)
        if (__k <= capacity() - __n) {
            _Tr::move(__p + __n, __s, __k);
            __set_size(__n + __k);
            return *this;
        }
        return __put(__n, 0, __s, __k);
    }
    _VXX_CONSTEXPR20 basic_string &append(const _Ch *__s)
    {
        return append(__s, _Tr::length(__s));
    }
    _VXX_CONSTEXPR20 basic_string &append(const basic_string &__s)
    {
        return append(__s.__p, __s.__n);
    }
    _VXX_CONSTEXPR20 basic_string &append(const basic_string &__s, size_t __i,
                                          size_t __k = npos)
    {
        return append(_View(__s).substr(__i, __k));
    }
    _VXX_CONSTEXPR20 basic_string &append(size_t __k, _Ch __c)
    {
        _Tr::assign(__open(__n, 0, __k), __k, __c);
        return *this;
    }
    _VXX_CONSTEXPR20 basic_string &append(initializer_list<_Ch> __l)
    {
        return append(__l.begin(), __l.size());
    }
    template <class _Tp, __if_view<_Tp> = 0>
    _VXX_CONSTEXPR20 basic_string &append(const _Tp &__t)
    {
        const _View __v = __t;
        return append(__v.data(), __v.size());
    }
    template <class _Tp, __if_view<_Tp> = 0>
    _VXX_CONSTEXPR20 basic_string &append(const _Tp &__t, size_t __i,
                                          size_t __k = npos)
    {
        return append(_View(__t).substr(__i, __k));
    }
    template <class _It, __if_iterator<_It> = 0>
    _VXX_CONSTEXPR20 basic_string &append(_It __f, _It __l)
    {
        return replace(__p + __n, __p + __n, __f, __l);
    }

    _VXX_CONSTEXPR20 basic_string &assign(const _Ch *__s, size_t __k)
    {
        return __put(0, __n, __s, __k);
    }
    _VXX_CONSTEXPR20 basic_string &assign(const _Ch *__s)
    {
        return assign(__s, _Tr::length(__s));
    }
    _VXX_CONSTEXPR20 basic_string &assign(const basic_string &__s)
    {
        return *this = __s;
    }
    _VXX_CONSTEXPR20 basic_string &assign(basic_string &&__s) noexcept(
        __moves_allocator<_Al> || allocator_traits<_Al>::is_always_equal::value)
    {
        return *this = static_cast<basic_string &&>(__s);
    }
    _VXX_CONSTEXPR20 basic_string &assign(const basic_string &__s, size_t __i,
                                          size_t __k = npos)
    {
        return assign(_View(__s).substr(__i, __k));
    }
    _VXX_CONSTEXPR20 basic_string &assign(size_t __k, _Ch __c)
    {
        _Tr::assign(__open(0, __n, __k), __k, __c);
        return *this;
    }
    _VXX_CONSTEXPR20 basic_string &assign(initializer_list<_Ch> __l)
    {
        return assign(__l.begin(), __l.size());
    }
    template <class _Tp, __if_view<_Tp> = 0>
    _VXX_CONSTEXPR20 basic_string &assign(const _Tp &__t)
    {
        const _View __v = __t;
        return assign(__v.data(), __v.size());
    }
    template <class _Tp, __if_view<_Tp> = 0>
    _VXX_CONSTEXPR20 basic_string &assign(const _Tp &__t, size_t __i,
                                          size_t __k = npos)
    {
        return assign(_View(__t).substr(__i, __k));
    }
    template <class _It, __if_iterator<_It> = 0>
    _VXX_CONSTEXPR20 basic_string &assign(_It __f, _It __l)
    {
        return replace(__p, __p + __n, __f, __l);
    }

    _VXX_CONSTEXPR20 basic_string &insert(size_t __i, const _Ch *__s,
                                          size_t __k)
    {
        return replace(__i, 0, __s, __k);
    }
    _VXX_CONSTEXPR20 basic_string &insert(size_t __i, const _Ch *__s)
    {
        return replace(__i, 0, __s, _Tr::length(__s));
    }
    _VXX_CONSTEXPR20 basic_string &insert(size_t __i, const basic_string &__s)
    {
        return replace(__i, 0, __s.__p, __s.__n);
    }
    _VXX_CONSTEXPR20 basic_string &insert(size_t __i, const basic_string &__s,
                                          size_t __j, size_t __k = npos)
    {
        return insert(__i, _View(__s).substr(__j, __k));
    }
    _VXX_CONSTEXPR20 basic_string &insert(size_t __i, size_t __k, _Ch __c)
    {
        return replace(__i, 0, __k, __c);
    }
    template <class _Tp, __if_view<_Tp> = 0>
    _VXX_CONSTEXPR20 basic_string &insert(size_t __i, const _Tp &__t)
    {
        const _View __v = __t;
        return replace(__i, 0, __v.data(), __v.size());
    }
    template <class _Tp, __if_view<_Tp> = 0>
    _VXX_CONSTEXPR20 basic_string &insert(size_t __i, const _Tp &__t,
                                          size_t __j, size_t __k = npos)
    {
        return insert(__i, _View(__t).substr(__j, __k));
    }
    _VXX_CONSTEXPR20 _Ch *insert(const _Ch *__at, _Ch __c)
    {
        return insert(__at, size_t(1), __c);
    }
    _VXX_CONSTEXPR20 _Ch *insert(const _Ch *__at, size_t __k, _Ch __c)
    {
        _Ch *const __hole = __open(static_cast<size_t>(__at - __p), 0, __k);
        _Tr::assign(__hole, __k, __c);
        return __hole;
    }
    template <class _It, __if_iterator<_It> = 0>
    _VXX_CONSTEXPR20 _Ch *insert(const _Ch *__at, _It __f, _It __l)
    {
        const size_t __i = static_cast<size_t>(__at - __p);
        replace(__at, __at, __f, __l);
        return __p + __i;
    }
    _VXX_CONSTEXPR20 _Ch *insert(const _Ch *__at, initializer_list<_Ch> __l)
    {
        return insert(__at, __l.begin(), __l.end());
    }

    _VXX_CONSTEXPR20 basic_string &erase(size_t __i = 0, size_t __k = npos)
    {
        __check(__i);
        __close(__i, __n - __i < __k ? __n - __i : __k);
        return *this;
    }
    _VXX_CONSTEXPR20 _Ch *erase(const _Ch *__at)
    {
        return erase(__at, __at + 1);
    }
    _VXX_CONSTEXPR20 _Ch *erase(const _Ch *__f, const _Ch *__l)
    {
        const size_t __i = static_cast<size_t>(__f - __p);
        __close(__i, static_cast<size_t>(__l - __f));
        return __p + __i;
    }

    _VXX_CONSTEXPR20 basic_string &replace(size_t __i, size_t __d,
                                           const _Ch *__s, size_t __k)
    {
        __check(__i);
        return __put(__i, __n - __i < __d ? __n - __i : __d, __s, __k);
    }
    _VXX_CONSTEXPR20 basic_string &replace(size_t __i, size_t __d,
                                           const _Ch *__s)
    {
        return replace(__i, __d, __s, _Tr::length(__s));
    }
    _VXX_CONSTEXPR20 basic_string &replace(size_t __i, size_t __d,
                                           const basic_string &__s)
    {
        return replace(__i, __d, __s.__p, __s.__n);
    }
    _VXX_CONSTEXPR20 basic_string &replace(size_t __i, size_t __d,
                                           const basic_string &__s, size_t __j,
                                           size_t __k = npos)
    {
        return replace(__i, __d, _View(__s).substr(__j, __k));
    }
    _VXX_CONSTEXPR20 basic_string &replace(size_t __i, size_t __d, size_t __k,
                                           _Ch __c)
    {
        __check(__i);
        _Tr::assign(__open(__i, __n - __i < __d ? __n - __i : __d, __k), __k,
                    __c);
        return *this;
    }
    template <class _Tp, __if_view<_Tp> = 0>
    _VXX_CONSTEXPR20 basic_string &replace(size_t __i, size_t __d,
                                           const _Tp &__t)
    {
        const _View __v = __t;
        return replace(__i, __d, __v.data(), __v.size());
    }
    template <class _Tp, __if_view<_Tp> = 0>
    _VXX_CONSTEXPR20 basic_string &replace(size_t __i, size_t __d,
                                           const _Tp &__t, size_t __j,
                                           size_t __k = npos)
    {
        return replace(__i, __d, _View(__t).substr(__j, __k));
    }
    _VXX_CONSTEXPR20 basic_string &replace(const _Ch *__f, const _Ch *__l,
                                           const _Ch *__s, size_t __k)
    {
        return __put(static_cast<size_t>(__f - __p),
                     static_cast<size_t>(__l - __f), __s, __k);
    }
    _VXX_CONSTEXPR20 basic_string &replace(const _Ch *__f, const _Ch *__l,
                                           const _Ch *__s)
    {
        return replace(__f, __l, __s, _Tr::length(__s));
    }
    _VXX_CONSTEXPR20 basic_string &replace(const _Ch *__f, const _Ch *__l,
                                           const basic_string &__s)
    {
        return replace(__f, __l, __s.__p, __s.__n);
    }
    _VXX_CONSTEXPR20 basic_string &replace(const _Ch *__f, const _Ch *__l,
                                           size_t __k, _Ch __c)
    {
        return replace(static_cast<size_t>(__f - __p),
                       static_cast<size_t>(__l - __f), __k, __c);
    }
    _VXX_CONSTEXPR20 basic_string &replace(const _Ch *__f, const _Ch *__l,
                                           initializer_list<_Ch> __s)
    {
        return replace(__f, __l, __s.begin(), __s.size());
    }
    template <class _Tp, __if_view<_Tp> = 0>
    _VXX_CONSTEXPR20 basic_string &replace(const _Ch *__f, const _Ch *__l,
                                           const _Tp &__t)
    {
        const _View __v = __t;
        return replace(__f, __l, __v.data(), __v.size());
    }
    template <class _It, __if_iterator<_It> = 0>
    _VXX_CONSTEXPR20 basic_string &replace(const _Ch *__f, const _Ch *__l,
                                           _It __g, _It __m)
    {
        if constexpr (__is_same(_It, _Ch *) || __is_same(_It, const _Ch *)) {
            return replace(__f, __l, static_cast<const _Ch *>(__g),
                           static_cast<size_t>(__m - __g));
        } else {
            const basic_string __s(__g, __m, __a);
            return replace(__f, __l, __s.__p, __s.__n);
        }
    }

    _VXX_CONSTEXPR20 size_t copy(_Ch *__to, size_t __k, size_t __i = 0) const
    {
        return _View(*this).copy(__to, __k, __i);
    }
    _VXX_CONSTEXPR20 void swap(basic_string &__s) noexcept(
        allocator_traits<_Al>::propagate_on_container_swap::value ||
        allocator_traits<_Al>::is_always_equal::value)
    {
        basic_string __old(static_cast<basic_string &&>(*this));
        __take(__s);
        __s.__take(__old);
        if constexpr (allocator_traits<
                          _Al>::propagate_on_container_swap::value) {
            using __v1::swap;
            swap(__a, __s.__a);
        }
    }

    // [string.ops]
    _VXX_CONSTEXPR20 basic_string substr(size_t __i = 0,
                                         size_t __k = npos) const
    {
        __check(__i);
        return basic_string(__p + __i, __n - __i < __k ? __n - __i : __k);
    }
#define _VXX_FIND(__name, __start)                                             \
    _VXX_CONSTEXPR20 size_t __name(const basic_string &__s,                    \
                                   size_t __i = __start) const noexcept        \
    {                                                                          \
        return _View(__p, __n).__name(__s.__p, __i, __s.__n);                  \
    }                                                                          \
    _VXX_CONSTEXPR20 size_t __name(const _Ch *__s, size_t __i, size_t __k)     \
        const                                                                  \
    {                                                                          \
        return _View(__p, __n).__name(__s, __i, __k);                          \
    }                                                                          \
    _VXX_CONSTEXPR20 size_t __name(const _Ch *__s, size_t __i = __start) const \
    {                                                                          \
        return _View(__p, __n).__name(__s, __i, _Tr::length(__s));             \
    }                                                                          \
    _VXX_CONSTEXPR20 size_t __name(_Ch __c, size_t __i = __start)              \
        const noexcept                                                         \
    {                                                                          \
        return _View(__p, __n).__name(__c, __i);                               \
    }                                                                          \
    template <class _Tp, __if_view<_Tp> = 0>                                   \
    _VXX_CONSTEXPR20 size_t __name(const _Tp &__t, size_t __i = __start)       \
        const noexcept                                                         \
    {                                                                          \
        return _View(__p, __n).__name(_View(__t), __i);                        \
    }
    _VXX_FIND(find, 0)
    _VXX_FIND(rfind, npos)
    _VXX_FIND(find_first_of, 0)
    _VXX_FIND(find_first_not_of, 0)
    _VXX_FIND(find_last_of, npos)
    _VXX_FIND(find_last_not_of, npos)
#undef _VXX_FIND
    _VXX_CONSTEXPR20 int compare(const basic_string &__s) const noexcept
    {
        return __v1::__compare_text<_Ch, _Tr>(__p, __n, __s.__p, __s.__n);
    }
    _VXX_CONSTEXPR20 int compare(size_t __i, size_t __k,
                                 const basic_string &__s) const
    {
        return _View(*this).compare(__i, __k, _View(__s));
    }
    _VXX_CONSTEXPR20 int compare(size_t __i, size_t __k,
                                 const basic_string &__s, size_t __j,
                                 size_t __m = npos) const
    {
        return _View(*this).compare(__i, __k, _View(__s), __j, __m);
    }
    _VXX_CONSTEXPR20 int compare(const _Ch *__s) const
    {
        return _View(*this).compare(__s);
    }
    _VXX_CONSTEXPR20 int compare(size_t __i, size_t __k, const _Ch *__s) const
    {
        return _View(*this).compare(__i, __k, __s);
    }
    _VXX_CONSTEXPR20 int compare(size_t __i, size_t __k, const _Ch *__s,
                                 size_t __m) const
    {
        return _View(*this).compare(__i, __k, __s, __m);
    }
    template <class _Tp, __if_view<_Tp> = 0>
    _VXX_CONSTEXPR20 int compare(const _Tp &__t) const noexcept
    {
        return _View(*this).compare(_View(__t));
    }
    template <class _Tp, __if_view<_Tp> = 0>
    _VXX_CONSTEXPR20 int compare(size_t __i, size_t __k, const _Tp &__t) const
    {
        return _View(*this).compare(__i, __k, _View(__t));
    }
    template <class _Tp, __if_view<_Tp> = 0>
    _VXX_CONSTEXPR20 int compare(size_t __i, size_t __k, const _Tp &__t,
                                 size_t __j, size_t __m = npos) const
    {
        return _View(*this).compare(__i, __k, _View(__t), __j, __m);
    }
#if __cplusplus >= 202002L
    constexpr bool starts_with(_View __s) const noexcept
    {
        return _View(*this).starts_with(__s);
    }
    constexpr bool starts_with(_Ch __c) const noexcept
    {
        return __n && _Tr::eq(*__p, __c);
    }
    constexpr bool starts_with(const _Ch *__s) const
    {
        return _View(*this).starts_with(__s);
    }
    constexpr bool ends_with(_View __s) const noexcept
    {
        return _View(*this).ends_with(__s);
    }
    constexpr bool ends_with(_Ch __c) const noexcept
    {
        return __n && _Tr::eq(__p[__n - 1], __c);
    }
    constexpr bool ends_with(const _Ch *__s) const
    {
        return _View(*this).ends_with(__s);
    }
#endif
#if __cplusplus > 202002L
    constexpr bool contains(_View __s) const noexcept
    {
        return _View(*this).contains(__s);
    }
    constexpr bool contains(_Ch __c) const noexcept
    {
        return _View(*this).contains(__c);
    }
    constexpr bool contains(const _Ch *__s) const
    {
        return _View(*this).contains(__s);
    }
#endif

  private:
    struct __undo_storage {
        basic_string *__of;
        _VXX_CONSTEXPR20 ~__undo_storage()
        {
            if (__of)
                __of->__reset();
        }
    };
    _VXX_CONSTEXPR20 bool __is_small() const noexcept
    {
        return __p == __small;
    }
    _VXX_CONSTEXPR20 void __check(size_t __i) const
    {
        if (__i > __n)
            __v1::__throw_out_of_range("string");
    }
    _VXX_CONSTEXPR20 void __set_size(size_t __k) noexcept
    {
        __n = __k;
        __p[__k] = _Ch();
    }
    // the characters inside become the storage.  (A constant expression has to begin their lives)
    _VXX_CONSTEXPR20 void __use_small() noexcept
    {
        if (__builtin_is_constant_evaluated())
            for (size_t __i = 0; __i != __room + 1; ++__i)
                __small[__i] = _Ch();
        __p = __small;
    }
    _VXX_CONSTEXPR20 void __start() noexcept
    {
        __use_small();
        __p[0] = _Ch();
    }
    _VXX_CONSTEXPR20 void __reset() noexcept
    {
        if (!__is_small())
            __v1::__deallocate(__a, __p, __capacity + 1);
        __n = 0;
        __start();
    }
    _VXX_CONSTEXPR20 void __take(basic_string &__s) noexcept
    {
        __n = __s.__n;
        if (__s.__is_small()) {
            __use_small();
            _Tr::copy(__p, __s.__p,
                      __builtin_is_constant_evaluated() ? __n + 1 : __room + 1);
        } else {
            __p = __s.__p;
            __capacity = __s.__capacity;
            __s.__use_small();
        }
        __s.__set_size(0);
    }
    _VXX_CONSTEXPR20 _Ch *__new_storage(size_t __k)
    {
        _Ch *const __q = __v1::__allocate(__a, __k + 1);
        if (__builtin_is_constant_evaluated())
            for (size_t __i = 0; __i != __k + 1; ++__i)
                ::new (static_cast<void *>(__q + __i)) _Ch();
        return __q;
    }
    // of a constructor: storage for k, and the length
    _VXX_CONSTEXPR20 void __make_room(size_t __k)
    {
        if (__k <= __room) {
            __use_small();
        } else {
            if (__k > max_size())
                __v1::__throw_length_error("string");
            __p = __new_storage(__k);
            __capacity = __k;
        }
        __set_size(__k);
    }
    _VXX_CONSTEXPR20 void __init(const _Ch *__s, size_t __k)
    {
        __make_room(__k);
        _Tr::copy(__p, __s, __k);
    }
    _VXX_CONSTEXPR20 size_t __larger(size_t __more) const
    {
        if (max_size() - __n < __more)
            __v1::__throw_length_error("string");
        const size_t __twice = 2 * capacity(), __need = __n + __more;
        return __need > __twice       ? __need
               : __twice < max_size() ? __twice
                                      : max_size();
    }
    _VXX_CONSTEXPR20 void __move_to(size_t __k)
    {
        if (__k > max_size())
            __v1::__throw_length_error("string");
        _Ch *const __old = __p;
        const size_t __old_capacity = capacity();
        const bool __was_small = __is_small();
        if (__k <= __room)
            __use_small();
        else
            __p = __new_storage(__k);
        // (the capacity has its bytes among the small characters: it is written when they are read)
        _Tr::copy(__p, __old, __n + 1);
        if (__k > __room)
            __capacity = __k;
        if (!__was_small)
            __v1::__deallocate(__a, __old, __old_capacity + 1);
    }
    // k characters for others to write, in the place of d at i
    _VXX_CONSTEXPR20 _Ch *__open(size_t __i, size_t __d, size_t __k)
    {
        if (__k > __d && __k - __d > capacity() - __n)
            __move_to(__larger(__k - __d));
        if (__k != __d)
            _Tr::move(__p + __i + __k, __p + __i + __d, __n - __i - __d);
        __set_size(__n - __d + __k);
        return __p + __i;
    }
    _VXX_CONSTEXPR20 void __close(size_t __i, size_t __d)
    {
        _Tr::move(__p + __i, __p + __i + __d, __n - __i - __d);
        __set_size(__n - __d);
    }
    _VXX_CONSTEXPR20 bool __is_ours(const _Ch *__s) const noexcept
    {
        if (__builtin_is_constant_evaluated()) {
            for (size_t __i = 0; __i <= __n; ++__i)
                if (__p + __i == __s)
                    return true;
            return false;
        }
        return !(__s < __p) && !(__p + __n < __s);
    }
    _VXX_CONSTEXPR20 basic_string &__put(size_t __i, size_t __d, const _Ch *__s,
                                         size_t __k)
    {
        if (__k && __is_ours(__s)) {
            const basic_string __copy(__s, __k, __a);
            _Tr::copy(__open(__i, __d, __k), __copy.__p, __k);
        } else {
            _Tr::copy(__open(__i, __d, __k), __s, __k);
        }
        return *this;
    }
};

template <class _It, class _Al = allocator<__value_of<_It>>,
          __if_iterator<_It> = 0>
basic_string(_It, _It, _Al = _Al())
    -> basic_string<__value_of<_It>, char_traits<__value_of<_It>>, _Al>;
template <class _Ch, class _Tr, class _Al = allocator<_Ch>>
explicit basic_string(basic_string_view<_Ch, _Tr>, const _Al & = _Al())
    -> basic_string<_Ch, _Tr, _Al>;

using string = basic_string<char>;
using wstring = basic_string<wchar_t>;
using u16string = basic_string<char16_t>;
using u32string = basic_string<char32_t>;
#if __cplusplus >= 202002L
using u8string = basic_string<char8_t>;
#endif
extern template class basic_string<char>;
extern template class basic_string<wchar_t>;

// [string.op.plus]
template <class _Ch, class _Tr, class _Al>
_VXX_CONSTEXPR20 basic_string<_Ch, _Tr, _Al>
__join(const _Ch *__x, size_t __n, const _Ch *__y, size_t __k, const _Al &__a)
{
    basic_string<_Ch, _Tr, _Al> __r(__a);
    __r.reserve(__n + __k);
    __r.append(__x, __n);
    __r.append(__y, __k);
    return __r;
}
template <class _Ch, class _Tr, class _Al>
_VXX_CONSTEXPR20 basic_string<_Ch, _Tr, _Al>
operator+(const basic_string<_Ch, _Tr, _Al> &__x,
          const basic_string<_Ch, _Tr, _Al> &__y)
{
    return __v1::__join<_Ch, _Tr, _Al>(
        __x.data(), __x.size(), __y.data(), __y.size(),
        allocator_traits<_Al>::select_on_container_copy_construction(
            __x.get_allocator()));
}
template <class _Ch, class _Tr, class _Al>
_VXX_CONSTEXPR20 basic_string<_Ch, _Tr, _Al>
operator+(const basic_string<_Ch, _Tr, _Al> &__x, const _Ch *__y)
{
    return __v1::__join<_Ch, _Tr, _Al>(
        __x.data(), __x.size(), __y, _Tr::length(__y),
        allocator_traits<_Al>::select_on_container_copy_construction(
            __x.get_allocator()));
}
template <class _Ch, class _Tr, class _Al>
_VXX_CONSTEXPR20 basic_string<_Ch, _Tr, _Al>
operator+(const _Ch *__x, const basic_string<_Ch, _Tr, _Al> &__y)
{
    return __v1::__join<_Ch, _Tr, _Al>(
        __x, _Tr::length(__x), __y.data(), __y.size(),
        allocator_traits<_Al>::select_on_container_copy_construction(
            __y.get_allocator()));
}
template <class _Ch, class _Tr, class _Al>
_VXX_CONSTEXPR20 basic_string<_Ch, _Tr, _Al>
operator+(const basic_string<_Ch, _Tr, _Al> &__x, _Ch __y)
{
    return __v1::__join<_Ch, _Tr, _Al>(
        __x.data(), __x.size(), &__y, 1,
        allocator_traits<_Al>::select_on_container_copy_construction(
            __x.get_allocator()));
}
template <class _Ch, class _Tr, class _Al>
_VXX_CONSTEXPR20 basic_string<_Ch, _Tr, _Al>
operator+(_Ch __x, const basic_string<_Ch, _Tr, _Al> &__y)
{
    return __v1::__join<_Ch, _Tr, _Al>(
        &__x, 1, __y.data(), __y.size(),
        allocator_traits<_Al>::select_on_container_copy_construction(
            __y.get_allocator()));
}
template <class _Ch, class _Tr, class _Al>
_VXX_CONSTEXPR20 basic_string<_Ch, _Tr, _Al>
operator+(basic_string<_Ch, _Tr, _Al> &&__x,
          const basic_string<_Ch, _Tr, _Al> &__y)
{
    return static_cast<basic_string<_Ch, _Tr, _Al> &&>(__x.append(__y));
}
template <class _Ch, class _Tr, class _Al>
_VXX_CONSTEXPR20 basic_string<_Ch, _Tr, _Al>
operator+(const basic_string<_Ch, _Tr, _Al> &__x,
          basic_string<_Ch, _Tr, _Al> &&__y)
{
    return static_cast<basic_string<_Ch, _Tr, _Al> &&>(__y.insert(0, __x));
}
template <class _Ch, class _Tr, class _Al>
_VXX_CONSTEXPR20 basic_string<_Ch, _Tr, _Al>
operator+(basic_string<_Ch, _Tr, _Al> &&__x, basic_string<_Ch, _Tr, _Al> &&__y)
{
    return static_cast<basic_string<_Ch, _Tr, _Al> &&>(__x.append(__y));
}
template <class _Ch, class _Tr, class _Al>
_VXX_CONSTEXPR20 basic_string<_Ch, _Tr, _Al>
operator+(const _Ch *__x, basic_string<_Ch, _Tr, _Al> &&__y)
{
    return static_cast<basic_string<_Ch, _Tr, _Al> &&>(__y.insert(0, __x));
}
template <class _Ch, class _Tr, class _Al>
_VXX_CONSTEXPR20 basic_string<_Ch, _Tr, _Al>
operator+(_Ch __x, basic_string<_Ch, _Tr, _Al> &&__y)
{
    return static_cast<basic_string<_Ch, _Tr, _Al> &&>(__y.insert(0, &__x, 1));
}
template <class _Ch, class _Tr, class _Al>
_VXX_CONSTEXPR20 basic_string<_Ch, _Tr, _Al>
operator+(basic_string<_Ch, _Tr, _Al> &&__x, const _Ch *__y)
{
    return static_cast<basic_string<_Ch, _Tr, _Al> &&>(__x.append(__y));
}
template <class _Ch, class _Tr, class _Al>
_VXX_CONSTEXPR20 basic_string<_Ch, _Tr, _Al>
operator+(basic_string<_Ch, _Tr, _Al> &&__x, _Ch __y)
{
    __x.push_back(__y);
    return static_cast<basic_string<_Ch, _Tr, _Al> &&>(__x);
}

// [string.cmp]
template <class _Ch, class _Tr, class _Al>
_VXX_CONSTEXPR20 bool
operator==(const basic_string<_Ch, _Tr, _Al> &__x,
           const basic_string<_Ch, _Tr, _Al> &__y) noexcept
{
    return __x.size() == __y.size() &&
           _Tr::compare(__x.data(), __y.data(), __x.size()) == 0;
}
template <class _Ch, class _Tr, class _Al>
_VXX_CONSTEXPR20 bool operator==(const basic_string<_Ch, _Tr, _Al> &__x,
                                 const _Ch *__y)
{
    const size_t __n = _Tr::length(__y);
    return __x.size() == __n && _Tr::compare(__x.data(), __y, __n) == 0;
}
#if __cplusplus >= 202002L
template <class _Ch, class _Tr, class _Al>
constexpr typename __traits_order<_Tr>::type
operator<=>(const basic_string<_Ch, _Tr, _Al> &__x,
            const basic_string<_Ch, _Tr, _Al> &__y) noexcept
{
    return static_cast<typename __traits_order<_Tr>::type>(__x.compare(__y) <=>
                                                           0);
}
template <class _Ch, class _Tr, class _Al>
constexpr typename __traits_order<_Tr>::type
operator<=>(const basic_string<_Ch, _Tr, _Al> &__x, const _Ch *__y)
{
    return static_cast<typename __traits_order<_Tr>::type>(__x.compare(__y) <=>
                                                           0);
}
#else
template <class _Ch, class _Tr, class _Al>
bool operator==(const _Ch *__x, const basic_string<_Ch, _Tr, _Al> &__y)
{
    return __y == __x;
}
#define _VXX_COMPARE(__op, __turned)                                           \
    template <class _Ch, class _Tr, class _Al>                                 \
    bool operator __op(const basic_string<_Ch, _Tr, _Al> &__x,                 \
                       const basic_string<_Ch, _Tr, _Al> &__y) noexcept        \
    {                                                                          \
        return __x.compare(__y) __op 0;                                        \
    }                                                                          \
    template <class _Ch, class _Tr, class _Al>                                 \
    bool operator __op(const basic_string<_Ch, _Tr, _Al> &__x, const _Ch *__y) \
    {                                                                          \
        return __x.compare(__y) __op 0;                                        \
    }                                                                          \
    template <class _Ch, class _Tr, class _Al>                                 \
    bool operator __op(const _Ch *__x, const basic_string<_Ch, _Tr, _Al> &__y) \
    {                                                                          \
        return __y.compare(__x) __turned 0;                                    \
    }
_VXX_COMPARE(!=, !=)
_VXX_COMPARE(<, >)
_VXX_COMPARE(>, <)
_VXX_COMPARE(<=, >=)
_VXX_COMPARE(>=, <=)
#undef _VXX_COMPARE
#endif
template <class _Ch, class _Tr, class _Al>
_VXX_CONSTEXPR20 void
swap(basic_string<_Ch, _Tr, _Al> &__x,
     basic_string<_Ch, _Tr, _Al> &__y) noexcept(noexcept(__x.swap(__y)))
{
    __x.swap(__y);
}
#if __cplusplus >= 202002L
template <class _Ch, class _Tr, class _Al, class _Pred>
constexpr size_t erase_if(basic_string<_Ch, _Tr, _Al> &__c, _Pred __pred)
{
    _Ch *__to = __c.data();
    for (_Ch *__from = __c.begin(); __from != __c.end(); ++__from)
        if (!__pred(*__from))
            *__to++ = *__from;
    const size_t __n = static_cast<size_t>(__c.end() - __to);
    __c.resize(__c.size() - __n);
    return __n;
}
template <class _Ch, class _Tr, class _Al, class _Up = _Ch>
constexpr size_t erase(basic_string<_Ch, _Tr, _Al> &__c, const _Up &__v)
{
    return __v1::erase_if(__c, [&](const _Ch &__e) { return __e == __v; });
}
#endif

// [string.conversions]
int stoi(const string &, size_t * = nullptr, int = 10);
long stol(const string &, size_t * = nullptr, int = 10);
unsigned long stoul(const string &, size_t * = nullptr, int = 10);
long long stoll(const string &, size_t * = nullptr, int = 10);
unsigned long long stoull(const string &, size_t * = nullptr, int = 10);
float stof(const string &, size_t * = nullptr);
double stod(const string &, size_t * = nullptr);
long double stold(const string &, size_t * = nullptr);
string to_string(int);
string to_string(unsigned);
string to_string(long);
string to_string(unsigned long);
string to_string(long long);
string to_string(unsigned long long);
string to_string(float);
string to_string(double);
string to_string(long double);
int stoi(const wstring &, size_t * = nullptr, int = 10);
long stol(const wstring &, size_t * = nullptr, int = 10);
unsigned long stoul(const wstring &, size_t * = nullptr, int = 10);
long long stoll(const wstring &, size_t * = nullptr, int = 10);
unsigned long long stoull(const wstring &, size_t * = nullptr, int = 10);
float stof(const wstring &, size_t * = nullptr);
double stod(const wstring &, size_t * = nullptr);
long double stold(const wstring &, size_t * = nullptr);
wstring to_wstring(int);
wstring to_wstring(unsigned);
wstring to_wstring(long);
wstring to_wstring(unsigned long);
wstring to_wstring(long long);
wstring to_wstring(unsigned long long);
wstring to_wstring(float);
wstring to_wstring(double);
wstring to_wstring(long double);

template <class _Ch, class _Al>
struct hash<basic_string<_Ch, char_traits<_Ch>, _Al>> {
    size_t operator()(
        const basic_string<_Ch, char_traits<_Ch>, _Al> &__s) const noexcept
    {
        return __v1::__hash_bytes(__s.data(), __s.size() * sizeof(_Ch));
    }
};

inline namespace literals
{
inline namespace string_literals
{
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wuser-defined-literals"
_VXX_CONSTEXPR20 inline string operator""s(const char *__s, size_t __n)
{
    return string(__s, __n);
}
_VXX_CONSTEXPR20 inline wstring operator""s(const wchar_t *__s, size_t __n)
{
    return wstring(__s, __n);
}
_VXX_CONSTEXPR20 inline u16string operator""s(const char16_t *__s, size_t __n)
{
    return u16string(__s, __n);
}
_VXX_CONSTEXPR20 inline u32string operator""s(const char32_t *__s, size_t __n)
{
    return u32string(__s, __n);
}
#if __cplusplus >= 202002L
_VXX_CONSTEXPR20 inline u8string operator""s(const char8_t *__s, size_t __n)
{
    return u8string(__s, __n);
}
#endif
#pragma clang diagnostic pop
} // namespace string_literals
} // namespace literals

} // namespace __v1
} // namespace std

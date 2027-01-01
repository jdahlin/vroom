// <vector> [vector.syn].
//
// Three addresses: the first object, the end of the objects, the end of the storage.  The iterators are plain
// addresses, which [vector.overview] leaves to us.
//
// Not here yet: the members for ranges (C++23).
#pragma once
#include <__v/memory.h>

namespace std
{
inline namespace __v1
{

template <class _Tp, class _Al = allocator<_Tp>> class vector
{
    static_assert(
        __is_same(typename _Al::value_type, _Tp),
        "the allocator is for another type [container.alloc.reqmts]/5");

    _Tp *__first = nullptr;
    _Tp *__last = nullptr;
    _Tp *__limit = nullptr;
    [[__no_unique_address__]] _Al __a;

  public:
    using value_type = _Tp;
    using allocator_type = _Al;
    using pointer = typename allocator_traits<_Al>::pointer;
    using const_pointer = typename allocator_traits<_Al>::const_pointer;
    using reference = _Tp &;
    using const_reference = const _Tp &;
    using size_type = size_t;
    using difference_type = ptrdiff_t;
    using iterator = _Tp *;
    using const_iterator = const _Tp *;
    using reverse_iterator = __v1::reverse_iterator<_Tp *>;
    using const_reverse_iterator = __v1::reverse_iterator<const _Tp *>;

    // [vector.cons].  Where a constructor makes objects, another one is done before: when one throws, ~vector ends what
    // is there, [first, last), and no guard is needed
    _VXX_CONSTEXPR20 vector() noexcept(noexcept(_Al())) : __a()
    {
    }
    _VXX_CONSTEXPR20 explicit vector(const _Al &__al) noexcept : __a(__al)
    {
    }
    _VXX_CONSTEXPR20 explicit vector(size_t __n, const _Al &__al = _Al())
        : vector(__al)
    {
        __get(__n);
        __append(__n);
    }
    _VXX_CONSTEXPR20 vector(size_t __n, const _Tp &__v, const _Al &__al = _Al())
        : vector(__al)
    {
        __get(__n);
        __append(__n, __v);
    }
    template <class _It, __if_iterator<_It> = 0>
    _VXX_CONSTEXPR20 vector(_It __f, _It __l, const _Al &__al = _Al())
        : vector(__al)
    {
        if constexpr (__is_forward<_It>) {
            __get(static_cast<size_t>(__v1::distance(__f, __l)));
            __append_range(__f, __l);
        } else {
            for (; __f != __l; ++__f)
                emplace_back(*__f);
        }
    }
    _VXX_CONSTEXPR20 vector(initializer_list<_Tp> __l, const _Al &__al = _Al())
        : vector(__al)
    {
        __get(__l.size());
        __append_range(__l.begin(), __l.end());
    }
    _VXX_CONSTEXPR20 vector(const vector &__x)
        : vector(allocator_traits<_Al>::select_on_container_copy_construction(
              __x.__a))
    {
        __get(__x.size());
        __append_range(static_cast<const _Tp *>(__x.__first),
                       static_cast<const _Tp *>(__x.__last));
    }
    _VXX_CONSTEXPR20 vector(const vector &__x,
                            const __type_identity_t<_Al> &__al)
        : vector(__al)
    {
        __get(__x.size());
        __append_range(static_cast<const _Tp *>(__x.__first),
                       static_cast<const _Tp *>(__x.__last));
    }
    _VXX_CONSTEXPR20 vector(vector &&__x) noexcept
        : __first(__x.__first), __last(__x.__last), __limit(__x.__limit),
          __a(static_cast<_Al &&>(__x.__a))
    {
        __x.__first = __x.__last = __x.__limit = nullptr;
    }
    _VXX_CONSTEXPR20 vector(vector &&__x, const __type_identity_t<_Al> &__al)
        : vector(__al)
    {
        if (__a == __x.__a) {
            __swap_storage(__x);
        } else {
            __get(__x.size());
            __append_range(move_iterator<_Tp *>(__x.__first),
                           move_iterator<_Tp *>(__x.__last));
        }
    }
    _VXX_CONSTEXPR20 ~vector()
    {
        if (__first) {
            __end_at(__first);
            __give_back();
        }
    }

    _VXX_CONSTEXPR20 vector &operator=(const vector &__x)
    {
        if (this == &__x)
            return *this;
        if constexpr (allocator_traits<
                          _Al>::propagate_on_container_copy_assignment::value) {
            if (!(__a == __x.__a))
                __free();
            __a = __x.__a;
        }
        __assign_sized(static_cast<const _Tp *>(__x.__first),
                       static_cast<const _Tp *>(__x.__last), __x.size());
        return *this;
    }
    _VXX_CONSTEXPR20 vector &operator=(vector &&__x) noexcept(
        allocator_traits<_Al>::propagate_on_container_move_assignment::value ||
        allocator_traits<_Al>::is_always_equal::value)
    {
        if (this == &__x)
            return *this;
        if constexpr (!allocator_traits<
                          _Al>::propagate_on_container_move_assignment::value &&
                      !allocator_traits<_Al>::is_always_equal::value) {
            if (!(__a == __x.__a)) {
                __assign_sized(move_iterator<_Tp *>(__x.__first),
                               move_iterator<_Tp *>(__x.__last), __x.size());
                return *this;
            }
        }
        __free();
        if constexpr (!__is_plain<_Al> &&
                      allocator_traits<
                          _Al>::propagate_on_container_move_assignment::value)
            __a = static_cast<_Al &&>(__x.__a);
        __swap_storage(__x);
        return *this;
    }
    _VXX_CONSTEXPR20 vector &operator=(initializer_list<_Tp> __l)
    {
        __assign_sized(__l.begin(), __l.end(), __l.size());
        return *this;
    }
    template <class _It, __if_iterator<_It> = 0>
    _VXX_CONSTEXPR20 void assign(_It __f, _It __l)
    {
        if constexpr (__is_forward<_It>) {
            __assign_sized(__f, __l,
                           static_cast<size_t>(__v1::distance(__f, __l)));
        } else {
            clear();
            for (; __f != __l; ++__f)
                emplace_back(*__f);
        }
    }
    _VXX_CONSTEXPR20 void assign(size_t __n, const _Tp &__v)
    {
        if (__n > capacity()) {
            __free();
            __get(__n);
            __append(__n, __v);
            return;
        }
        _Tp *__to = __first, *const __end = __first + __n;
        for (; __to != __end && __to != __last; ++__to)
            *__to = __v;
        if (__to != __end)
            __append(static_cast<size_t>(__end - __to), __v);
        else
            __end_at(__end);
    }
    _VXX_CONSTEXPR20 void assign(initializer_list<_Tp> __l)
    {
        __assign_sized(__l.begin(), __l.end(), __l.size());
    }
    _VXX_CONSTEXPR20 _Al get_allocator() const noexcept
    {
        return __a;
    }

    _VXX_CONSTEXPR20 _Tp *begin() noexcept
    {
        return __first;
    }
    _VXX_CONSTEXPR20 const _Tp *begin() const noexcept
    {
        return __first;
    }
    _VXX_CONSTEXPR20 _Tp *end() noexcept
    {
        return __last;
    }
    _VXX_CONSTEXPR20 const _Tp *end() const noexcept
    {
        return __last;
    }
    _VXX_CONSTEXPR20 const _Tp *cbegin() const noexcept
    {
        return __first;
    }
    _VXX_CONSTEXPR20 const _Tp *cend() const noexcept
    {
        return __last;
    }
    _VXX_CONSTEXPR20 reverse_iterator rbegin() noexcept
    {
        return reverse_iterator(__last);
    }
    _VXX_CONSTEXPR20 const_reverse_iterator rbegin() const noexcept
    {
        return const_reverse_iterator(__last);
    }
    _VXX_CONSTEXPR20 reverse_iterator rend() noexcept
    {
        return reverse_iterator(__first);
    }
    _VXX_CONSTEXPR20 const_reverse_iterator rend() const noexcept
    {
        return const_reverse_iterator(__first);
    }
    _VXX_CONSTEXPR20 const_reverse_iterator crbegin() const noexcept
    {
        return const_reverse_iterator(__last);
    }
    _VXX_CONSTEXPR20 const_reverse_iterator crend() const noexcept
    {
        return const_reverse_iterator(__first);
    }

    // [vector.capacity]
    [[nodiscard]] _VXX_CONSTEXPR20 bool empty() const noexcept
    {
        return __first == __last;
    }
    _VXX_CONSTEXPR20 size_t size() const noexcept
    {
        return static_cast<size_t>(__last - __first);
    }
    _VXX_CONSTEXPR20 size_t capacity() const noexcept
    {
        return static_cast<size_t>(__limit - __first);
    }
    _VXX_CONSTEXPR20 size_t max_size() const noexcept
    {
        if constexpr (!__is_plain<_Al>) {
            const size_t __n = allocator_traits<_Al>::max_size(__a);
            return __n < __most ? __n : __most;
        } else {
            return __most;
        }
    }
    _VXX_CONSTEXPR20 void reserve(size_t __n)
    {
        if (__n > capacity()) {
            if (__n > max_size())
                __v1::__throw_length_error("vector::reserve");
            __move_to(__n);
        }
    }
    _VXX_CONSTEXPR20 void shrink_to_fit()
    {
        if (__last == __limit)
            return;
        if (__first == __last)
            __free();
        else
            __move_to(static_cast<size_t>(__last - __first));
    }
    _VXX_CONSTEXPR20 void resize(size_t __n)
    {
        __resize(__n);
    }
    _VXX_CONSTEXPR20 void resize(size_t __n, const _Tp &__v)
    {
        __resize(__n, __v);
    }

    _VXX_CONSTEXPR20 _Tp &operator[](size_t __i) noexcept
    {
        return __first[__i];
    }
    _VXX_CONSTEXPR20 const _Tp &operator[](size_t __i) const noexcept
    {
        return __first[__i];
    }
    _VXX_CONSTEXPR20 _Tp &at(size_t __i)
    {
        if (__i >= size())
            __v1::__throw_out_of_range("vector::at");
        return __first[__i];
    }
    _VXX_CONSTEXPR20 const _Tp &at(size_t __i) const
    {
        if (__i >= size())
            __v1::__throw_out_of_range("vector::at");
        return __first[__i];
    }
    _VXX_CONSTEXPR20 _Tp &front() noexcept
    {
        return *__first;
    }
    _VXX_CONSTEXPR20 const _Tp &front() const noexcept
    {
        return *__first;
    }
    _VXX_CONSTEXPR20 _Tp &back() noexcept
    {
        return __last[-1];
    }
    _VXX_CONSTEXPR20 const _Tp &back() const noexcept
    {
        return __last[-1];
    }
    _VXX_CONSTEXPR20 _Tp *data() noexcept
    {
        return __first;
    }
    _VXX_CONSTEXPR20 const _Tp *data() const noexcept
    {
        return __first;
    }

    // [vector.modifiers]
    _VXX_CONSTEXPR20 void push_back(const _Tp &__v)
    {
        if (__last == __limit) {
            __grow_for(__v);
            return;
        }
        if constexpr (__is_plain<_Al>)
            ::new (static_cast<void *>(__last)) _Tp(__v);
        else
            allocator_traits<_Al>::construct(__a, __last, __v);
        ++__last;
    }
    _VXX_CONSTEXPR20 void push_back(_Tp &&__v)
    {
        if (__last == __limit) {
            __grow_for(static_cast<_Tp &&>(__v));
            return;
        }
        if constexpr (__is_plain<_Al>)
            ::new (static_cast<void *>(__last)) _Tp(static_cast<_Tp &&>(__v));
        else
            allocator_traits<_Al>::construct(__a, __last,
                                             static_cast<_Tp &&>(__v));
        ++__last;
    }
    template <class... _Args>
    _VXX_CONSTEXPR20 _Tp &emplace_back(_Args &&...__args)
    {
        if (__last == __limit) {
            __grow_for(static_cast<_Args &&>(__args)...);
            return __last[-1];
        }
        if constexpr (__is_plain<_Al>)
            ::new (static_cast<void *>(__last))
                _Tp(static_cast<_Args &&>(__args)...);
        else
            allocator_traits<_Al>::construct(__a, __last,
                                             static_cast<_Args &&>(__args)...);
        return *__last++;
    }
    _VXX_CONSTEXPR20 void pop_back()
    {
        __end_at(__last - 1);
    }
    template <class... _Args>
    _VXX_CONSTEXPR20 _Tp *emplace(const _Tp *__at, _Args &&...__args)
    {
        const size_t __i = static_cast<size_t>(__at - __first);
        if (__at == __last) {
            emplace_back(static_cast<_Args &&>(__args)...);
        } else if constexpr (__is_plain<_Al>) {
            // (made first: the arguments may be of an element that moves)
            _Tp __v(static_cast<_Args &&>(__args)...);
            __open(__i);
            __first[__i] = static_cast<_Tp &&>(__v);
        } else {
            vector __v(__a);
            __v.emplace_back(static_cast<_Args &&>(__args)...);
            __open(__i);
            __first[__i] = static_cast<_Tp &&>(*__v.__first);
        }
        return __first + __i;
    }
    _VXX_CONSTEXPR20 _Tp *insert(const _Tp *__at, const _Tp &__v)
    {
        return emplace(__at, __v);
    }
    _VXX_CONSTEXPR20 _Tp *insert(const _Tp *__at, _Tp &&__v)
    {
        return emplace(__at, static_cast<_Tp &&>(__v));
    }
    // several go behind the others, and are turned into place: what throws leaves a whole vector
    _VXX_CONSTEXPR20 _Tp *insert(const _Tp *__at, size_t __n, const _Tp &__v)
    {
        const size_t __i = static_cast<size_t>(__at - __first), __old = size();
        resize(__old + __n, __v);
        __turn(__first + __i, __first + __old, __last);
        return __first + __i;
    }
    template <class _It, __if_iterator<_It> = 0>
    _VXX_CONSTEXPR20 _Tp *insert(const _Tp *__at, _It __f, _It __l)
    {
        const size_t __i = static_cast<size_t>(__at - __first), __old = size();
        if constexpr (__is_forward<_It>) {
            const size_t __n = static_cast<size_t>(__v1::distance(__f, __l));
            if (static_cast<size_t>(__limit - __last) < __n)
                __move_to(__v1::__grown(__old, __n, max_size()));
            if constexpr (__is_bytes_from<_It>)
                if (!__builtin_is_constant_evaluated() && __n) {
                    __builtin_memmove(static_cast<void *>(__first + __i + __n),
                                      static_cast<const void *>(__first + __i),
                                      (__old - __i) * sizeof(_Tp));
                    __builtin_memcpy(static_cast<void *>(__first + __i),
                                     static_cast<const void *>(__f),
                                     __n * sizeof(_Tp));
                    __last += __n;
                    return __first + __i;
                }
            __append_range(__f, __l);
        } else {
            for (; __f != __l; ++__f)
                emplace_back(*__f);
        }
        __turn(__first + __i, __first + __old, __last);
        return __first + __i;
    }
    _VXX_CONSTEXPR20 _Tp *insert(const _Tp *__at, initializer_list<_Tp> __l)
    {
        return insert(__at, __l.begin(), __l.end());
    }
    _VXX_CONSTEXPR20 _Tp *erase(const _Tp *__at)
    {
        return erase(__at, __at + 1);
    }
    _VXX_CONSTEXPR20 _Tp *erase(const _Tp *__f, const _Tp *__l)
    {
        _Tp *const __hole = __first + (__f - __first);
        if (__f == __l)
            return __hole;
        _Tp *__to = __hole;
        for (_Tp *__from = __first + (__l - __first); __from != __last;
             ++__from, ++__to)
            *__to = static_cast<_Tp &&>(*__from);
        __end_at(__to);
        return __hole;
    }
    _VXX_CONSTEXPR20 void swap(vector &__x) noexcept(
        allocator_traits<_Al>::propagate_on_container_swap::value ||
        allocator_traits<_Al>::is_always_equal::value)
    {
        __swap_storage(__x);
        if constexpr (allocator_traits<
                          _Al>::propagate_on_container_swap::value) {
            using __v1::swap;
            swap(__a, __x.__a);
        }
    }
    _VXX_CONSTEXPR20 void clear() noexcept
    {
        __end_at(__first);
    }

  private:
    static constexpr size_t __most = static_cast<size_t>(-1) / 2 / sizeof(_Tp);
    // whether an object made from *_It is a copy of its bytes
    template <class _It>
    static constexpr bool __is_bytes_from =
        __is_plain<_Al> && __is_trivially_copyable(_Tp) && __is_pointer(_It) &&
        __is_same(__remove_cv(__remove_pointer(_It)), _Tp);

    _VXX_CONSTEXPR20 _Tp *__new(size_t __n)
    {
        if constexpr (__is_plain<_Al>)
            return __a.allocate(__n);
        else
            return __v1::__to_address(
                allocator_traits<_Al>::allocate(__a, __n));
    }
    _VXX_CONSTEXPR20 void __give_back() noexcept
    {
        if constexpr (__is_pointer(pointer))
            __a.deallocate(__first, static_cast<size_t>(__limit - __first));
        else
            __a.deallocate(pointer_traits<pointer>::pointer_to(*__first),
                           static_cast<size_t>(__limit - __first));
    }
    // the first storage
    _VXX_CONSTEXPR20 void __get(size_t __n)
    {
        if (!__n)
            return;
        if (__n > max_size())
            __v1::__throw_length_error("vector");
        __first = __last = __new(__n);
        __limit = __first + __n;
    }
    _VXX_CONSTEXPR20 void __free() noexcept
    {
        if (__first) {
            __end_at(__first);
            __give_back();
            __first = __last = __limit = nullptr;
        }
    }
    _VXX_CONSTEXPR20 void __swap_storage(vector &__x) noexcept
    {
        _Tp *__f = __first, *__l = __last, *__e = __limit;
        __first = __x.__first;
        __last = __x.__last;
        __limit = __x.__limit;
        __x.__first = __f;
        __x.__last = __l;
        __x.__limit = __e;
    }
    // the objects from p on end
    _VXX_CONSTEXPR20 void __end_at(_Tp *__p) noexcept
    {
        if constexpr (!__is_plain<_Al>) {
            while (__last != __p)
                allocator_traits<_Al>::destroy(__a, --__last);
        } else if constexpr (__is_trivially_destructible(_Tp)) {
            __last = __p;
        } else {
            while (__last != __p)
                (--__last)->~_Tp();
        }
    }
    // n objects at the end, for which there is room
    template <class... _Value>
    _VXX_CONSTEXPR20 void __append(size_t __n, const _Value &...__v)
    {
        if constexpr (__is_plain<_Al> && sizeof...(_Value) == 0 &&
                      __is_scalar(_Tp) && !__is_member_pointer(_Tp))
            if (!__builtin_is_constant_evaluated()) {
                if (__n)
                    __builtin_memset(static_cast<void *>(__last), 0,
                                     __n * sizeof(_Tp));
                __last += __n;
                return;
            }
        for (; __n; --__n, ++__last)
            if constexpr (__is_plain<_Al>)
                ::new (static_cast<void *>(__last)) _Tp(__v...);
            else
                allocator_traits<_Al>::construct(__a, __last, __v...);
    }
    template <class _It> _VXX_CONSTEXPR20 void __append_range(_It __f, _It __l)
    {
        if constexpr (__is_bytes_from<_It>)
            if (!__builtin_is_constant_evaluated()) {
                const size_t __n = static_cast<size_t>(__l - __f);
                if (__n)
                    __builtin_memcpy(static_cast<void *>(__last),
                                     static_cast<const void *>(__f),
                                     __n * sizeof(_Tp));
                __last += __n;
                return;
            }
        for (; __f != __l; ++__f, ++__last)
            if constexpr (__is_plain<_Al>)
                ::new (static_cast<void *>(__last)) _Tp(*__f);
            else
                allocator_traits<_Al>::construct(__a, __last, *__f);
    }

    // ---- other storage ----
    // Objects whose move can't throw are moved, and the old ones end as they go: nothing can stop half way.  Others are
    // copied, if they can be, so that the old ones are whole when one throws ([vector.modifiers]/2)
    static constexpr bool __moves = __is_nothrow_constructible(_Tp, _Tp &&) ||
                                    !__is_constructible(_Tp, const _Tp &);

    // the objects go to the storage of an empty vector, which becomes ours
    _VXX_CONSTEXPR20 void __move_into(vector &__to)
    {
        if constexpr (__is_plain<_Al> && __is_relocatable<_Tp>)
            if (!__builtin_is_constant_evaluated()) {
                const size_t __n = static_cast<size_t>(__last - __first);
                if (__n)
                    __builtin_memcpy(static_cast<void *>(__to.__last),
                                     static_cast<const void *>(__first),
                                     __n * sizeof(_Tp));
                __to.__last += __n;
                __last = __first;
                __swap_storage(__to);
                return;
            }
        for (_Tp *__from = __first; __from != __last; ++__from, ++__to.__last)
            if constexpr (!__is_plain<_Al>)
                allocator_traits<_Al>::construct(
                    __a, __to.__last,
                    static_cast<conditional_t<__moves, _Tp &&, const _Tp &>>(
                        *__from));
            else if constexpr (__moves)
                ::new (static_cast<void *>(__to.__last))
                    _Tp(static_cast<_Tp &&>(*__from));
            else
                ::new (static_cast<void *>(__to.__last))
                    _Tp(static_cast<const _Tp &>(*__from));
        __swap_storage(__to);
    }
    _VXX_CONSTEXPR20 void __move_to(size_t __n)
    {
        vector __to(__a);
        __to.__get(__n);
        __move_into(__to);
    }
    template <class... _Args>
    [[__gnu__::__noinline__]] _VXX_CONSTEXPR20 void
    __grow_for(_Args &&...__args)
    {
        const size_t __count = static_cast<size_t>(__last - __first);
        vector __to(__a);
        __to.__get(__v1::__grown(__count, 1, max_size()));
        if constexpr (__is_plain<_Al> &&
                      __is_nothrow_constructible(_Tp, _Tp &&)) {
            // (before the others move: the arguments may be of one of them)
            ::new (static_cast<void *>(__to.__first + __count))
                _Tp(static_cast<_Args &&>(__args)...);
            __move_into(__to);
            ++__last;
        } else if constexpr (!__moves) {
            // (copies leave the arguments as they are)
            for (_Tp *__from = __first; __from != __last; ++__from)
                __to.emplace_back(static_cast<const _Tp &>(*__from));
            __to.emplace_back(static_cast<_Args &&>(__args)...);
            __swap_storage(__to);
        } else {
            vector __one(__a);
            __one.__get(1);
            __one.emplace_back(static_cast<_Args &&>(__args)...);
            __move_into(__to);
            emplace_back(static_cast<_Tp &&>(*__one.__first));
        }
    }
    // takes back what an append made, unless all of it is there
    struct __tail {
        vector &__v;
        size_t __count;
        _VXX_CONSTEXPR20 ~__tail()
        {
            __v.__end_at(__v.__first + __count);
        }
    };
    template <class... _Value>
    _VXX_CONSTEXPR20 void __resize(size_t __n, const _Value &...__v)
    {
        const size_t __count = static_cast<size_t>(__last - __first);
        if (__n <= __count) {
            __end_at(__first + __n);
        } else if (__n > capacity()) {
            // (the value may be an element: the new ones are made while the old ones are there)
            vector __to(__a);
            __to.__get(__v1::__grown(__count, __n - __count, max_size()));
            if constexpr (__is_plain<_Al> &&
                          __is_nothrow_constructible(_Tp, _Tp &&)) {
                vector __more(__a);
                __more.__first = __more.__last =
                    __to.__first +
                    __count; // (a part of the storage, to hold its objects)
                __part __p{__more};
                __more.__append(__n - __count, __v...);
                __more.__last = __more.__first;
                __move_into(__to);
                __last = __first + __n;
            } else {
                for (_Tp *__from = __first; __from != __last; ++__from)
                    __to.emplace_back(
                        static_cast<
                            conditional_t<__moves, _Tp &&, const _Tp &>>(
                            *__from));
                __to.__append(__n - __count, __v...);
                __swap_storage(__to);
            }
        } else if constexpr (__is_nothrow_constructible(_Tp,
                                                        const _Value &...)) {
            __append(__n - __count, __v...);
        } else {
            __tail __t{*this, __count};
            __append(__n - __count, __v...);
            __t.__count = __n;
        }
    }
    // ends the objects of a vector that does not own its storage
    struct __part {
        vector &__v;
        _VXX_CONSTEXPR20 ~__part()
        {
            __v.__end_at(__v.__first);
            __v.__first = __v.__last = nullptr;
        }
    };
    template <class _It>
    _VXX_CONSTEXPR20 void __assign_sized(_It __f, _It __l, size_t __n)
    {
        if (__n > capacity()) {
            __free();
            __get(__n);
        }
        if constexpr (__is_bytes_from<_It>)
            if (!__builtin_is_constant_evaluated()) {
                if (__n)
                    __builtin_memmove(static_cast<void *>(__first),
                                      static_cast<const void *>(__f),
                                      __n * sizeof(_Tp));
                __last = __first + __n;
                return;
            }
        _Tp *__to = __first;
        for (; __f != __l && __to != __last; ++__f, ++__to)
            *__to = *__f;
        if (__f != __l)
            __append_range(__f, __l);
        else
            __end_at(__to);
    }
    // room for an assignment to [i], which is not the end
    _VXX_CONSTEXPR20 void __open(size_t __i)
    {
        if (__last == __limit)
            __move_to(__v1::__grown(static_cast<size_t>(__last - __first), 1,
                                    max_size()));
        _Tp *const __at = __first + __i;
        if constexpr (__is_plain<_Al> && __is_trivially_copyable(_Tp))
            if (!__builtin_is_constant_evaluated()) {
                __builtin_memmove(static_cast<void *>(__at + 1),
                                  static_cast<const void *>(__at),
                                  static_cast<size_t>(__last - __at) *
                                      sizeof(_Tp));
                ++__last;
                return;
            }
        emplace_back(static_cast<_Tp &&>(__last[-1]));
        for (_Tp *__to = __last - 2; __to != __at; --__to)
            *__to = static_cast<_Tp &&>(__to[-1]);
    }
    // [f, m) and [m, l) change places
    _VXX_CONSTEXPR20 static void __turn(_Tp *__f, _Tp *__m, _Tp *__l)
    {
        if (__f == __m || __m == __l)
            return;
        __reverse(__f, __m);
        __reverse(__m, __l);
        __reverse(__f, __l);
    }
    _VXX_CONSTEXPR20 static void __reverse(_Tp *__f, _Tp *__l)
    {
        using __v1::swap;
        while (__f < --__l)
            swap(*__f++, *__l);
    }
};
template <class _Tp, class _Al>
inline constexpr bool __is_relocatable<vector<_Tp, _Al>> = __is_plain<_Al>;

template <class _It, class _Al = allocator<__value_of<_It>>,
          __if_iterator<_It> = 0>
vector(_It, _It, _Al = _Al()) -> vector<__value_of<_It>, _Al>;

template <class _Tp, class _Al>
_VXX_CONSTEXPR20 bool operator==(const vector<_Tp, _Al> &__x,
                                 const vector<_Tp, _Al> &__y)
{
    if (__x.size() != __y.size())
        return false;
    for (auto __i = __x.begin(), __j = __y.begin(); __i != __x.end();
         ++__i, ++__j)
        if (!(*__i == *__j))
            return false;
    return true;
}
#if __cplusplus >= 202002L
template <class _Tp, class _Al>
constexpr __synth_result<_Tp> operator<=>(const vector<_Tp, _Al> &__x,
                                          const vector<_Tp, _Al> &__y)
{
    auto __i = __x.begin(), __j = __y.begin();
    for (; __i != __x.end() && __j != __y.end(); ++__i, ++__j)
        if (auto __c = __v1::__synth_three_way(*__i, *__j); __c != 0)
            return __c;
    return __x.size() <=> __y.size();
}
#else
template <class _Tp, class _Al>
bool operator!=(const vector<_Tp, _Al> &__x, const vector<_Tp, _Al> &__y)
{
    return !(__x == __y);
}
template <class _Tp, class _Al>
bool operator<(const vector<_Tp, _Al> &__x, const vector<_Tp, _Al> &__y)
{
    auto __i = __x.begin(), __j = __y.begin();
    for (; __i != __x.end() && __j != __y.end(); ++__i, ++__j) {
        if (*__i < *__j)
            return true;
        if (*__j < *__i)
            return false;
    }
    return __j != __y.end();
}
template <class _Tp, class _Al>
bool operator>(const vector<_Tp, _Al> &__x, const vector<_Tp, _Al> &__y)
{
    return __y < __x;
}
template <class _Tp, class _Al>
bool operator<=(const vector<_Tp, _Al> &__x, const vector<_Tp, _Al> &__y)
{
    return !(__y < __x);
}
template <class _Tp, class _Al>
bool operator>=(const vector<_Tp, _Al> &__x, const vector<_Tp, _Al> &__y)
{
    return !(__x < __y);
}
#endif
template <class _Tp, class _Al>
_VXX_CONSTEXPR20 void
swap(vector<_Tp, _Al> &__x,
     vector<_Tp, _Al> &__y) noexcept(noexcept(__x.swap(__y)))
{
    __x.swap(__y);
}
#if __cplusplus >= 202002L
template <class _Tp, class _Al, class _Pred>
constexpr size_t erase_if(vector<_Tp, _Al> &__c, _Pred __pred)
{
    auto __to = __c.begin();
    for (auto __from = __c.begin(); __from != __c.end(); ++__from)
        if (!__pred(*__from)) {
            if (__to != __from)
                *__to = static_cast<_Tp &&>(*__from);
            ++__to;
        }
    const size_t __n = static_cast<size_t>(__c.end() - __to);
    __c.erase(__to, __c.end());
    return __n;
}
template <class _Tp, class _Al, class _Up = _Tp>
constexpr size_t erase(vector<_Tp, _Al> &__c, const _Up &__v)
{
    return __v1::erase_if(__c, [&](const _Tp &__e) { return __e == __v; });
}
#endif

} // namespace __v1
} // namespace std

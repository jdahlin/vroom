// <deque> [deque.syn].
//
// Blocks of 2^n elements, and a table of them.  An element has a position, which counts from the table's first block, and
// an iterator is the table and a position: so it stays what it is while nothing is put in, which is what the standard
// asks for.  A block that is not used is kept for the other end.
#pragma once
#include <__v/node.h>

namespace std
{
inline namespace __v1
{

template <class _Tp>
inline constexpr unsigned __block_shift =
    sizeof(_Tp) <= 16 ? 8 - (sizeof(_Tp) > 1) - (sizeof(_Tp) > 2) -
                            (sizeof(_Tp) > 4) - (sizeof(_Tp) > 8)
                      : (sizeof(_Tp) <= 64 ? 3 : 2);

template <class _Vp> struct __deque_iterator {
    using value_type = __remove_const(_Vp);
    using iterator_category = random_access_iterator_tag;
    using difference_type = ptrdiff_t;
    using pointer = _Vp *;
    using reference = _Vp &;
    value_type **__blocks;
    size_t __i;

    __deque_iterator() noexcept : __blocks(), __i()
    {
    }
    __deque_iterator(value_type **__b, size_t __at) noexcept
        : __blocks(__b), __i(__at)
    {
    }
    __deque_iterator(
        conditional_t<__is_const(_Vp), __deque_iterator<__remove_const(_Vp)>,
                      __nothing>
            __x) noexcept
        : __blocks(__x.__blocks), __i(__x.__i)
    {
    }
    _Vp &operator*() const noexcept
    {
        constexpr unsigned __s = __block_shift<value_type>;
        return __blocks[__i >> __s][__i & ((size_t(1) << __s) - 1)];
    }
    _Vp *operator->() const noexcept
    {
        return __builtin_addressof(**this);
    }
    _Vp &operator[](ptrdiff_t __n) const noexcept
    {
        return *(*this + __n);
    }
    __deque_iterator &operator++() noexcept
    {
        ++__i;
        return *this;
    }
    __deque_iterator operator++(int) noexcept
    {
        return {__blocks, __i++};
    }
    __deque_iterator &operator--() noexcept
    {
        --__i;
        return *this;
    }
    __deque_iterator operator--(int) noexcept
    {
        return {__blocks, __i--};
    }
    __deque_iterator &operator+=(ptrdiff_t __n) noexcept
    {
        __i += static_cast<size_t>(__n);
        return *this;
    }
    __deque_iterator &operator-=(ptrdiff_t __n) noexcept
    {
        __i -= static_cast<size_t>(__n);
        return *this;
    }
    __deque_iterator operator+(ptrdiff_t __n) const noexcept
    {
        return {__blocks, __i + static_cast<size_t>(__n)};
    }
    __deque_iterator operator-(ptrdiff_t __n) const noexcept
    {
        return {__blocks, __i - static_cast<size_t>(__n)};
    }
    friend __deque_iterator operator+(ptrdiff_t __n,
                                      __deque_iterator __x) noexcept
    {
        return __x + __n;
    }
    friend ptrdiff_t operator-(__deque_iterator __x,
                               __deque_iterator __y) noexcept
    {
        return static_cast<ptrdiff_t>(__x.__i - __y.__i);
    }
    friend bool operator==(__deque_iterator __x, __deque_iterator __y) noexcept
    {
        return __x.__i == __y.__i;
    }
#if __cplusplus >= 202002L
    friend strong_ordering operator<=>(__deque_iterator __x,
                                       __deque_iterator __y) noexcept
    {
        return __x.__i <=> __y.__i;
    }
#else
    friend bool operator!=(__deque_iterator __x, __deque_iterator __y) noexcept
    {
        return __x.__i != __y.__i;
    }
    friend bool operator<(__deque_iterator __x, __deque_iterator __y) noexcept
    {
        return __x.__i < __y.__i;
    }
    friend bool operator>(__deque_iterator __x, __deque_iterator __y) noexcept
    {
        return __x.__i > __y.__i;
    }
    friend bool operator<=(__deque_iterator __x, __deque_iterator __y) noexcept
    {
        return __x.__i <= __y.__i;
    }
    friend bool operator>=(__deque_iterator __x, __deque_iterator __y) noexcept
    {
        return __x.__i >= __y.__i;
    }
#endif
};

template <class _Tp, class _Al = allocator<_Tp>> class deque
{
    static_assert(
        __is_same(typename _Al::value_type, _Tp),
        "the allocator is for another type [container.alloc.reqmts]/5");
    static constexpr unsigned __shift = __block_shift<_Tp>;
    static constexpr size_t __size = size_t(1) << __shift;
    // the elements are [first, last) of the count blocks, of which each may be null
    _Tp **__blocks = nullptr;
    size_t __count = 0;
    size_t __first = 0;
    size_t __last = 0;
    [[__no_unique_address__]] _Al __a;

    _Tp &__at(size_t __i) const noexcept
    {
        return __blocks[__i >> __shift][__i & (__size - 1)];
    }
    // a table with room at the end, or at the start
    void __make_room(bool __front)
    {
        const size_t __begin = __first >> __shift;
        const size_t __end = (__last + __size - 1) >> __shift;
        const size_t __used = __end - __begin;
        // as many places at the other end as there are used: they, and the blocks they have, go to this end
        size_t __new = __count;
        if (__used * 2 > __count || __count < 4)
            __new = __count < 4 ? 4 : __count * 2;
        const size_t __start = __front ? __new - __used - (__new - __used) / 4
                                       : (__new - __used) / 4;
        __node_allocator<_Tp *, _Al> __b(__a);
        _Tp **__to = __v1::__allocate(__b, __new);
        for (size_t __i = 0; __i != __new; ++__i)
            __to[__i] = nullptr;
        for (size_t __i = 0; __i != __used; ++__i)
            __to[__start + __i] = __blocks[__begin + __i];
        size_t __free = __front ? 0 : __start + __used;
        const size_t __limit = __front ? __start : __new;
        for (size_t __i = 0; __i != __count; ++__i) {
            if ((__i >= __begin && __i < __end) || !__blocks[__i])
                continue;
            // (the one that is next to the used ones first)
            if (__free == __limit)
                __v1::__deallocate(__a, __blocks[__i], __size);
            else
                __to[__front ? __limit - 1 - __free++ : __free++] =
                    __blocks[__i];
        }
        if (__blocks)
            __v1::__deallocate(__b, __blocks, __count);
        __blocks = __to;
        __count = __new;
        __last = __last - __first;
        __first = (__start << __shift) + (__first & (__size - 1));
        __last += __first;
    }
    // storage for the element at the end, or before the start
    _Tp *__next()
    {
        if (__last == __count << __shift)
            __make_room(false);
        _Tp *&__b = __blocks[__last >> __shift];
        if (!__b)
            __b = __v1::__allocate(__a, __size);
        return __b + (__last & (__size - 1));
    }
    _Tp *__previous()
    {
        if (!__first)
            __make_room(true);
        const size_t __i = __first - 1;
        _Tp *&__b = __blocks[__i >> __shift];
        if (!__b)
            __b = __v1::__allocate(__a, __size);
        return __b + (__i & (__size - 1));
    }
    void __end_at(size_t __i) noexcept
    {
        if constexpr (!__is_plain<_Al> || !__is_trivially_destructible(_Tp))
            while (__last != __i) {
                --__last;
                __v1::__destroy(__a, &__at(__last), &__at(__last) + 1);
            }
        __last = __i;
    }
    void __free() noexcept
    {
        if (!__blocks)
            return;
        for (size_t __i = 0; __i != __count; ++__i)
            if (__blocks[__i])
                __v1::__deallocate(__a, __blocks[__i], __size);
        __node_allocator<_Tp *, _Al> __b(__a);
        __v1::__deallocate(__b, __blocks, __count);
        __blocks = nullptr;
        __count = __first = __last = 0;
    }
    void __take(deque &__x) noexcept
    {
        __blocks = __x.__blocks;
        __count = __x.__count;
        __first = __x.__first;
        __last = __x.__last;
        __x.__blocks = nullptr;
        __x.__count = __x.__first = __x.__last = 0;
    }

  public:
    using value_type = _Tp;
    using allocator_type = _Al;
    using pointer = typename allocator_traits<_Al>::pointer;
    using const_pointer = typename allocator_traits<_Al>::const_pointer;
    using reference = _Tp &;
    using const_reference = const _Tp &;
    using size_type = size_t;
    using difference_type = ptrdiff_t;
    using iterator = __deque_iterator<_Tp>;
    using const_iterator = __deque_iterator<const _Tp>;
    using reverse_iterator = __v1::reverse_iterator<iterator>;
    using const_reverse_iterator = __v1::reverse_iterator<const_iterator>;

    // [deque.cons]
    deque() noexcept(noexcept(_Al())) : __a()
    {
    }
    explicit deque(const _Al &__al) noexcept : __a(__al)
    {
    }
    explicit deque(size_t __n, const _Al &__al = _Al()) : deque(__al)
    {
        while (__n--)
            emplace_back();
    }
    deque(size_t __n, const _Tp &__v, const _Al &__al = _Al()) : deque(__al)
    {
        while (__n--)
            emplace_back(__v);
    }
    template <class _It, __if_iterator<_It> = 0>
    deque(_It __f, _It __l, const _Al &__al = _Al()) : deque(__al)
    {
        for (; __f != __l; ++__f)
            emplace_back(*__f);
    }
    deque(initializer_list<_Tp> __l, const _Al &__al = _Al())
        : deque(__l.begin(), __l.end(), __al)
    {
    }
    deque(const deque &__x)
        : deque(__x.begin(), __x.end(),
                allocator_traits<_Al>::select_on_container_copy_construction(
                    __x.__a))
    {
    }
    deque(const deque &__x, const __type_identity_t<_Al> &__al)
        : deque(__x.begin(), __x.end(), __al)
    {
    }
    deque(deque &&__x) noexcept : __a(static_cast<_Al &&>(__x.__a))
    {
        __take(__x);
    }
    deque(deque &&__x, const __type_identity_t<_Al> &__al) : deque(__al)
    {
        if (__a == __x.__a)
            __take(__x);
        else
            for (_Tp &__v : __x)
                emplace_back(static_cast<_Tp &&>(__v));
    }
    ~deque()
    {
        __end_at(__first);
        __free();
    }
    deque &operator=(const deque &__x)
    {
        if (this == &__x)
            return *this;
        if constexpr (allocator_traits<
                          _Al>::propagate_on_container_copy_assignment::value) {
            if (!(__a == __x.__a)) {
                clear();
                __free();
            }
            __a = __x.__a;
        }
        assign(__x.begin(), __x.end());
        return *this;
    }
    deque &operator=(deque &&__x) noexcept(
        allocator_traits<_Al>::is_always_equal::value)
    {
        if (this == &__x)
            return *this;
        clear();
        if (__moves_allocator<_Al> || __a == __x.__a) {
            __free();
            if constexpr (__moves_allocator<_Al>)
                __a = static_cast<_Al &&>(__x.__a);
            __take(__x);
        } else {
            for (_Tp &__v : __x)
                emplace_back(static_cast<_Tp &&>(__v));
        }
        return *this;
    }
    deque &operator=(initializer_list<_Tp> __l)
    {
        assign(__l.begin(), __l.end());
        return *this;
    }
    template <class _It, __if_iterator<_It> = 0> void assign(_It __f, _It __l)
    {
        size_t __i = __first;
        for (; __f != __l && __i != __last; ++__f, ++__i)
            __at(__i) = *__f;
        __end_at(__i);
        for (; __f != __l; ++__f)
            emplace_back(*__f);
    }
    void assign(size_t __n, const _Tp &__v)
    {
        deque __x(__n, __v, __a);
        swap(__x);
    }
    void assign(initializer_list<_Tp> __l)
    {
        assign(__l.begin(), __l.end());
    }
    _Al get_allocator() const noexcept
    {
        return __a;
    }

    iterator begin() noexcept
    {
        return {__blocks, __first};
    }
    const_iterator begin() const noexcept
    {
        return {__blocks, __first};
    }
    const_iterator cbegin() const noexcept
    {
        return {__blocks, __first};
    }
    iterator end() noexcept
    {
        return {__blocks, __last};
    }
    const_iterator end() const noexcept
    {
        return {__blocks, __last};
    }
    const_iterator cend() const noexcept
    {
        return {__blocks, __last};
    }
    reverse_iterator rbegin() noexcept
    {
        return reverse_iterator(end());
    }
    const_reverse_iterator rbegin() const noexcept
    {
        return const_reverse_iterator(end());
    }
    const_reverse_iterator crbegin() const noexcept
    {
        return rbegin();
    }
    reverse_iterator rend() noexcept
    {
        return reverse_iterator(begin());
    }
    const_reverse_iterator rend() const noexcept
    {
        return const_reverse_iterator(begin());
    }
    const_reverse_iterator crend() const noexcept
    {
        return rend();
    }
    [[nodiscard]] bool empty() const noexcept
    {
        return __first == __last;
    }
    size_t size() const noexcept
    {
        return __last - __first;
    }
    size_t max_size() const noexcept
    {
        return static_cast<size_t>(__PTRDIFF_MAX__) / sizeof(_Tp);
    }
    void resize(size_t __n)
    {
        if (__n < size())
            __end_at(__first + __n);
        while (size() < __n)
            emplace_back();
    }
    void resize(size_t __n, const _Tp &__v)
    {
        if (__n < size())
            __end_at(__first + __n);
        while (size() < __n)
            emplace_back(__v);
    }
    void shrink_to_fit()
    {
        deque __x(move_iterator<iterator>(begin()),
                  move_iterator<iterator>(end()), __a);
        swap(__x);
    }
    _Tp &operator[](size_t __i)
    {
        return __at(__first + __i);
    }
    const _Tp &operator[](size_t __i) const
    {
        return __at(__first + __i);
    }
    _Tp &at(size_t __i)
    {
        if (__i >= size())
            __v1::__throw_out_of_range("deque::at");
        return __at(__first + __i);
    }
    const _Tp &at(size_t __i) const
    {
        if (__i >= size())
            __v1::__throw_out_of_range("deque::at");
        return __at(__first + __i);
    }
    _Tp &front()
    {
        return __at(__first);
    }
    const _Tp &front() const
    {
        return __at(__first);
    }
    _Tp &back()
    {
        return __at(__last - 1);
    }
    const _Tp &back() const
    {
        return __at(__last - 1);
    }

    // [deque.modifiers].  (The elements do not move when the table does, so an argument in this deque stays)
    template <class... _Args> _Tp &emplace_back(_Args &&...__args)
    {
        _Tp *__p = __next();
        __v1::__construct(__a, __p, static_cast<_Args &&>(__args)...);
        ++__last;
        return *__p;
    }
    template <class... _Args> _Tp &emplace_front(_Args &&...__args)
    {
        _Tp *__p = __previous();
        __v1::__construct(__a, __p, static_cast<_Args &&>(__args)...);
        --__first;
        return *__p;
    }
    void push_back(const _Tp &__v)
    {
        emplace_back(__v);
    }
    void push_back(_Tp &&__v)
    {
        emplace_back(static_cast<_Tp &&>(__v));
    }
    void push_front(const _Tp &__v)
    {
        emplace_front(__v);
    }
    void push_front(_Tp &&__v)
    {
        emplace_front(static_cast<_Tp &&>(__v));
    }
    void pop_back()
    {
        __end_at(__last - 1);
    }
    void pop_front()
    {
        _Tp *__p = &__at(__first);
        ++__first;
        __v1::__destroy(__a, __p, __p + 1);
    }
    template <class... _Args>
    iterator emplace(const_iterator __p, _Args &&...__args)
    {
        const size_t __i = __p.__i - __first;
        if (__i == size()) {
            emplace_back(static_cast<_Args &&>(__args)...);
        } else if (!__i) {
            emplace_front(static_cast<_Args &&>(__args)...);
        } else {
            _Tp __v(static_cast<_Args &&>(__args)...);
            __open(__i, 1);
            __at(__first + __i) = static_cast<_Tp &&>(__v);
        }
        return {__blocks, __first + __i};
    }
    iterator insert(const_iterator __p, const _Tp &__v)
    {
        return emplace(__p, __v);
    }
    iterator insert(const_iterator __p, _Tp &&__v)
    {
        return emplace(__p, static_cast<_Tp &&>(__v));
    }
    iterator insert(const_iterator __p, size_t __n, const _Tp &__v)
    {
        deque __x(__n, __v, __a);
        return __insert(__p, move_iterator<iterator>(__x.begin()),
                        move_iterator<iterator>(__x.end()));
    }
    template <class _It, __if_iterator<_It> = 0>
    iterator insert(const_iterator __p, _It __f, _It __l)
    {
        return __insert(__p, __f, __l);
    }
    iterator insert(const_iterator __p, initializer_list<_Tp> __l)
    {
        return __insert(__p, __l.begin(), __l.end());
    }
    iterator erase(const_iterator __p)
    {
        return erase(__p, __p + 1);
    }
    iterator erase(const_iterator __f, const_iterator __l)
    {
        const size_t __n = __l.__i - __f.__i;
        if (!__n)
            return {__blocks, __f.__i};
        if (__f.__i - __first < __last - __l.__i) {
            // the ones before move up
            for (size_t __i = __f.__i; __i != __first;) {
                --__i;
                __at(__i + __n) = static_cast<_Tp &&>(__at(__i));
            }
            for (size_t __i = 0; __i != __n; ++__i)
                pop_front();
            return {__blocks, __l.__i};
        }
        for (size_t __i = __l.__i; __i != __last; ++__i)
            __at(__i - __n) = static_cast<_Tp &&>(__at(__i));
        __end_at(__last - __n);
        return {__blocks, __f.__i};
    }
    void
    swap(deque &__x) noexcept(allocator_traits<_Al>::is_always_equal::value)
    {
        __v1::swap(__blocks, __x.__blocks);
        __v1::swap(__count, __x.__count);
        __v1::swap(__first, __x.__first);
        __v1::swap(__last, __x.__last);
        if constexpr (allocator_traits<
                          _Al>::propagate_on_container_swap::value) {
            using __v1::swap;
            swap(__a, __x.__a);
        }
    }
    void clear() noexcept
    {
        __end_at(__first);
    }

  private:
    // makes n more elements, where [i, i + n) are to be assigned.  0 < i < size
    void __open(size_t __i, size_t __n)
    {
        const size_t __old = size();
        if (__i < __old / 2) {
            for (size_t __k = 0; __k != __n; ++__k)
                emplace_front(static_cast<_Tp &&>(__at(__first + __n - 1)));
            for (size_t __k = __n; __k < __i; ++__k)
                __at(__first + __k) =
                    static_cast<_Tp &&>(__at(__first + __k + __n));
        } else {
            for (size_t __k = 0; __k != __n; ++__k)
                emplace_back(static_cast<_Tp &&>(__at(__last - __n)));
            for (size_t __k = __old - __n; __k > __i;) {
                --__k;
                __at(__first + __k + __n) =
                    static_cast<_Tp &&>(__at(__first + __k));
            }
        }
    }
    template <class _It> iterator __insert(const_iterator __p, _It __f, _It __l)
    {
        // put at the nearer end, and turned into their place
        const size_t __i = __p.__i - __first, __old = size();
        if (__i < __old / 2) {
            size_t __n = 0;
            for (; __f != __l; ++__f, ++__n)
                emplace_front(*__f);
            __reverse(0, __n);
            __turn(0, __n, __n + __i);
        } else {
            for (; __f != __l; ++__f)
                emplace_back(*__f);
            __turn(__i, __old, size());
        }
        return {__blocks, __first + __i};
    }
    void __reverse(size_t __f, size_t __l)
    {
        using __v1::swap;
        while (__f < __l && __f < --__l)
            swap(__at(__first + __f++), __at(__first + __l));
    }
    void __turn(size_t __f, size_t __m, size_t __l)
    {
        if (__f == __m || __m == __l)
            return;
        __reverse(__f, __m);
        __reverse(__m, __l);
        __reverse(__f, __l);
    }
};
template <class _Tp, class _Al>
inline constexpr bool __is_relocatable<deque<_Tp, _Al>> = __is_plain<_Al>;
template <class _It, class _Al = allocator<__value_of<_It>>,
          __if_iterator<_It> = 0>
deque(_It, _It, _Al = _Al()) -> deque<__value_of<_It>, _Al>;

_VXX_RELATION((class _Tp, class _Al), (deque<_Tp, _Al>), ==,
              __x.size() == __y.size() && __v1::__same_elements(__x, __y))
_VXX_UNEQUAL((class _Tp, class _Al), (deque<_Tp, _Al>))
_VXX_ORDER((class _Tp, class _Al), (deque<_Tp, _Al>))
_VXX_SWAP((class _Tp, class _Al), (deque<_Tp, _Al>))
#if __cplusplus >= 202002L
template <class _Tp, class _Al, class _Pred>
size_t erase_if(deque<_Tp, _Al> &__d, _Pred __pred)
{
    const size_t __n = __d.size();
    size_t __to = 0;
    for (size_t __i = 0; __i != __n; ++__i)
        if (!__pred(__d[__i])) {
            if (__to != __i)
                __d[__to] = static_cast<_Tp &&>(__d[__i]);
            ++__to;
        }
    __d.erase(__d.begin() + static_cast<ptrdiff_t>(__to), __d.end());
    return __n - __to;
}
template <class _Tp, class _Al, class _Up>
size_t erase(deque<_Tp, _Al> &__d, const _Up &__v)
{
    return __v1::erase_if(__d, [&](auto &__x) -> bool { return __x == __v; });
}
#endif

} // namespace __v1
} // namespace std

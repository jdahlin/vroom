// <list> and <forward_list> [list.syn], [forward.list.syn].
#pragma once
#include <__v/node.h>

namespace std
{
inline namespace __v1
{

struct __list_links {
    __list_links *__next, *__prev;
    // puts [first, last] before this one, from wherever they are
    void __take(__list_links *__first, __list_links *__last) noexcept
    {
        __first->__prev->__next = __last->__next;
        __last->__next->__prev = __first->__prev;
        __first->__prev = __prev;
        __last->__next = this;
        __prev->__next = __first;
        __prev = __last;
    }
};
// gives back the nodes of a ring, but for its head, that are nothing but storage
void __free_list(__list_links *) noexcept;
struct __chain_link {
    __chain_link *__next;
};
void __free_chain(__chain_link *) noexcept;

template <class _Vp> struct __list_iterator {
    using iterator_category = bidirectional_iterator_tag;
    using value_type = __remove_const(_Vp);
    using difference_type = ptrdiff_t;
    using pointer = _Vp *;
    using reference = _Vp &;
    __list_links *__n;

    __list_iterator() noexcept : __n()
    {
    }
    explicit __list_iterator(__list_links *__m) noexcept : __n(__m)
    {
    }
    __list_iterator(
        conditional_t<__is_const(_Vp), __list_iterator<__remove_const(_Vp)>,
                      __nothing>
            __x) noexcept
        : __n(__x.__n)
    {
    }
    _Vp &operator*() const noexcept
    {
        return static_cast<__node<__list_links, __remove_const(_Vp)> *>(__n)
            ->__v;
    }
    _Vp *operator->() const noexcept
    {
        return __builtin_addressof(**this);
    }
    __list_iterator &operator++() noexcept
    {
        __n = __n->__next;
        return *this;
    }
    __list_iterator operator++(int) noexcept
    {
        __list_iterator __x = *this;
        __n = __n->__next;
        return __x;
    }
    __list_iterator &operator--() noexcept
    {
        __n = __n->__prev;
        return *this;
    }
    __list_iterator operator--(int) noexcept
    {
        __list_iterator __x = *this;
        __n = __n->__prev;
        return __x;
    }
    friend bool operator==(__list_iterator __x, __list_iterator __y) noexcept
    {
        return __x.__n == __y.__n;
    }
#if __cplusplus < 202002L
    friend bool operator!=(__list_iterator __x, __list_iterator __y) noexcept
    {
        return __x.__n != __y.__n;
    }
#endif
};

// (remove and unique say how many from C++20 on)
#if __cplusplus >= 202002L
using __removed = size_t;
#else
using __removed = void;
#endif

template <class _Tp, class _Al = allocator<_Tp>> class list
{
    static_assert(
        __is_same(typename _Al::value_type, _Tp),
        "the allocator is for another type [container.alloc.reqmts]/5");
    using _Node = __node<__list_links, _Tp>;
    __list_links __h{&__h, &__h};
    size_t __n = 0;
    [[__no_unique_address__]] _Al __a;

    __list_links *__end_of() const noexcept
    {
        return const_cast<__list_links *>(&__h);
    }
    template <class... _Args>
    __list_links *__add(__list_links *__at, _Args &&...__args)
    {
        __list_links *__m =
            __v1::__make_node<_Node>(__a, static_cast<_Args &&>(__args)...);
        __m->__next = __m->__prev = __m;
        __at->__take(__m, __m);
        ++__n;
        return __m;
    }
    __list_links *__drop(__list_links *__m) noexcept
    {
        __list_links *__next = __m->__next;
        __m->__prev->__next = __next;
        __next->__prev = __m->__prev;
        __v1::__end_node(__a, static_cast<_Node *>(__m));
        --__n;
        return __next;
    }
    static _Tp &__of(__list_links *__m) noexcept
    {
        return static_cast<_Node *>(__m)->__v;
    }
    void __take_all(list &__x) noexcept
    {
        if (!__x.__n)
            return;
        __h.__take(__x.__h.__next, __x.__h.__prev);
        __n += __x.__n;
        __x.__n = 0;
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
    using iterator = __list_iterator<_Tp>;
    using const_iterator = __list_iterator<const _Tp>;
    using reverse_iterator = __v1::reverse_iterator<iterator>;
    using const_reverse_iterator = __v1::reverse_iterator<const_iterator>;

    // [list.cons]
    list() noexcept(__is_nothrow_constructible(_Al)) : __a()
    {
    }
    explicit list(const _Al &__al) noexcept : __a(__al)
    {
    }
    explicit list(size_t __count, const _Al &__al = _Al()) : list(__al)
    {
        while (__count--)
            __add(&__h);
    }
    list(size_t __count, const _Tp &__v, const _Al &__al = _Al()) : list(__al)
    {
        while (__count--)
            __add(&__h, __v);
    }
    template <class _It, __if_iterator<_It> = 0>
    list(_It __f, _It __l, const _Al &__al = _Al()) : list(__al)
    {
        for (; __f != __l; ++__f)
            __add(&__h, *__f);
    }
    list(initializer_list<_Tp> __l, const _Al &__al = _Al())
        : list(__l.begin(), __l.end(), __al)
    {
    }
    list(const list &__x)
        : list(__x.begin(), __x.end(),
               allocator_traits<_Al>::select_on_container_copy_construction(
                   __x.__a))
    {
    }
    list(const list &__x, const __type_identity_t<_Al> &__al)
        : list(__x.begin(), __x.end(), __al)
    {
    }
    list(list &&__x) noexcept : __a(static_cast<_Al &&>(__x.__a))
    {
        __take_all(__x);
    }
    list(list &&__x, const __type_identity_t<_Al> &__al) : list(__al)
    {
        if (__a == __x.__a)
            __take_all(__x);
        else
            for (_Tp &__v : __x)
                __add(&__h, static_cast<_Tp &&>(__v));
    }
    ~list()
    {
        clear();
    }
    list &operator=(const list &__x)
    {
        if (this == __builtin_addressof(__x))
            return *this;
        if constexpr (allocator_traits<
                          _Al>::propagate_on_container_copy_assignment::value) {
            if (!(__a == __x.__a))
                clear();
            __a = __x.__a;
        }
        assign(__x.begin(), __x.end());
        return *this;
    }
    list &operator=(list &&__x) noexcept(
        allocator_traits<_Al>::is_always_equal::value)
    {
        if (this == __builtin_addressof(__x))
            return *this;
        clear();
        if constexpr (__moves_allocator<_Al>)
            __a = static_cast<_Al &&>(__x.__a);
        if (__a == __x.__a)
            __take_all(__x);
        else
            for (_Tp &__v : __x)
                __add(&__h, static_cast<_Tp &&>(__v));
        return *this;
    }
    list &operator=(initializer_list<_Tp> __l)
    {
        assign(__l.begin(), __l.end());
        return *this;
    }
    template <class _It, __if_iterator<_It> = 0> void assign(_It __f, _It __l)
    {
        __list_links *__m = __h.__next;
        for (; __f != __l && __m != &__h; ++__f, __m = __m->__next)
            __of(__m) = *__f;
        while (__m != &__h)
            __m = __drop(__m);
        for (; __f != __l; ++__f)
            __add(&__h, *__f);
    }
    void assign(size_t __count, const _Tp &__v)
    {
        list(__count, __v, __a).swap(*this);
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
        return iterator(__h.__next);
    }
    const_iterator begin() const noexcept
    {
        return const_iterator(__h.__next);
    }
    const_iterator cbegin() const noexcept
    {
        return begin();
    }
    iterator end() noexcept
    {
        return iterator(&__h);
    }
    const_iterator end() const noexcept
    {
        return const_iterator(__end_of());
    }
    const_iterator cend() const noexcept
    {
        return end();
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
        return !__n;
    }
    size_t size() const noexcept
    {
        return __n;
    }
    size_t max_size() const noexcept
    {
        return static_cast<size_t>(__PTRDIFF_MAX__) / sizeof(_Node);
    }
    void resize(size_t __count)
    {
        while (__n > __count)
            __drop(__h.__prev);
        while (__n < __count)
            __add(&__h);
    }
    void resize(size_t __count, const _Tp &__v)
    {
        while (__n > __count)
            __drop(__h.__prev);
        while (__n < __count)
            __add(&__h, __v);
    }
    _Tp &front()
    {
        return __of(__h.__next);
    }
    const _Tp &front() const
    {
        return __of(__h.__next);
    }
    _Tp &back()
    {
        return __of(__h.__prev);
    }
    const _Tp &back() const
    {
        return __of(__h.__prev);
    }

    // [list.modifiers]
    template <class... _Args> _Tp &emplace_front(_Args &&...__args)
    {
        return __of(__add(__h.__next, static_cast<_Args &&>(__args)...));
    }
    template <class... _Args> _Tp &emplace_back(_Args &&...__args)
    {
        return __of(__add(&__h, static_cast<_Args &&>(__args)...));
    }
    void push_front(const _Tp &__v)
    {
        __add(__h.__next, __v);
    }
    void push_front(_Tp &&__v)
    {
        __add(__h.__next, static_cast<_Tp &&>(__v));
    }
    void push_back(const _Tp &__v)
    {
        __add(&__h, __v);
    }
    void push_back(_Tp &&__v)
    {
        __add(&__h, static_cast<_Tp &&>(__v));
    }
    void pop_front()
    {
        __drop(__h.__next);
    }
    void pop_back()
    {
        __drop(__h.__prev);
    }
    template <class... _Args>
    iterator emplace(const_iterator __i, _Args &&...__args)
    {
        return iterator(__add(__i.__n, static_cast<_Args &&>(__args)...));
    }
    iterator insert(const_iterator __i, const _Tp &__v)
    {
        return iterator(__add(__i.__n, __v));
    }
    iterator insert(const_iterator __i, _Tp &&__v)
    {
        return iterator(__add(__i.__n, static_cast<_Tp &&>(__v)));
    }
    iterator insert(const_iterator __i, size_t __count, const _Tp &__v)
    {
        return __splice_all(__i, list(__count, __v, __a));
    }
    template <class _It, __if_iterator<_It> = 0>
    iterator insert(const_iterator __i, _It __f, _It __l)
    {
        return __splice_all(__i, list(__f, __l, __a));
    }
    iterator insert(const_iterator __i, initializer_list<_Tp> __l)
    {
        return __splice_all(__i, list(__l, __a));
    }
    iterator erase(const_iterator __i)
    {
        return iterator(__drop(__i.__n));
    }
    iterator erase(const_iterator __f, const_iterator __l)
    {
        while (__f.__n != __l.__n)
            __f.__n = __drop(__f.__n);
        return iterator(__l.__n);
    }
    void swap(list &__x) noexcept(allocator_traits<_Al>::is_always_equal::value)
    {
        list __y(__a);
        __y.__take_all(*this);
        __take_all(__x);
        __x.__take_all(__y);
        if constexpr (allocator_traits<
                          _Al>::propagate_on_container_swap::value) {
            using __v1::swap;
            swap(__a, __x.__a);
        }
    }
    void clear() noexcept
    {
        if (!__n)
            return;
        if constexpr (__ends_simply<_Al, _Tp>)
            __v1::__free_list(&__h);
        else
            for (__list_links *__m = __h.__next; __m != &__h;) {
                __list_links *__next = __m->__next;
                __v1::__end_node(__a, static_cast<_Node *>(__m));
                __m = __next;
            }
        __h.__next = __h.__prev = &__h;
        __n = 0;
    }

    // [list.ops]
    void splice(const_iterator __i, list &__x)
    {
        if (!__x.__n)
            return;
        __i.__n->__take(__x.__h.__next, __x.__h.__prev);
        __n += __x.__n;
        __x.__n = 0;
    }
    void splice(const_iterator __i, list &&__x)
    {
        splice(__i, __x);
    }
    void splice(const_iterator __i, list &__x, const_iterator __j)
    {
        if (__i.__n == __j.__n || __i.__n == __j.__n->__next)
            return;
        __i.__n->__take(__j.__n, __j.__n);
        --__x.__n;
        ++__n;
    }
    void splice(const_iterator __i, list &&__x, const_iterator __j)
    {
        splice(__i, __x, __j);
    }
    void splice(const_iterator __i, list &__x, const_iterator __f,
                const_iterator __l)
    {
        if (__f.__n == __l.__n || __i.__n == __l.__n)
            return;
        if (this != __builtin_addressof(__x))
            for (__list_links *__m = __f.__n; __m != __l.__n;
                 __m = __m->__next) {
                --__x.__n;
                ++__n;
            }
        __i.__n->__take(__f.__n, __l.__n->__prev);
    }
    void splice(const_iterator __i, list &&__x, const_iterator __f,
                const_iterator __l)
    {
        splice(__i, __x, __f, __l);
    }
    // (what goes is kept until the end: the argument may be in it)
    template <class _Pred> __removed remove_if(_Pred __pred)
    {
        list __gone(__a);
        for (__list_links *__m = __h.__next; __m != &__h;) {
            __list_links *__next = __m->__next;
            if (__pred(__of(__m)))
                __gone.splice(__gone.end(), *this, const_iterator(__m));
            __m = __next;
        }
        return __removed(__gone.__n);
    }
    __removed remove(const _Tp &__v)
    {
        return remove_if([&](const _Tp &__x) -> bool { return __x == __v; });
    }
    template <class _Pred> __removed unique(_Pred __pred)
    {
        list __gone(__a);
        for (__list_links *__m = __h.__next; __m != &__h;) {
            __list_links *__next = __m->__next;
            if (__next != &__h && __pred(__of(__next), __of(__m)))
                __gone.splice(__gone.end(), *this, const_iterator(__next));
            else
                __m = __next;
        }
        return __removed(__gone.__n);
    }
    __removed unique()
    {
        return unique(equal_to<_Tp>());
    }
    template <class _Cmp> void merge(list &__x, _Cmp __cmp)
    {
        if (this == __builtin_addressof(__x))
            return;
        __list_links *__m = __h.__next;
        while (__m != &__h && __x.__n) {
            if (__cmp(__of(__x.__h.__next), __of(__m)))
                splice(const_iterator(__m), __x, __x.begin());
            else
                __m = __m->__next;
        }
        splice(end(), __x);
    }
    void merge(list &__x)
    {
        merge(__x, less<_Tp>());
    }
    template <class _Cmp> void merge(list &&__x, _Cmp __cmp)
    {
        merge(__x, static_cast<_Cmp &&>(__cmp));
    }
    void merge(list &&__x)
    {
        merge(__x, less<_Tp>());
    }
    template <class _Cmp> void sort(_Cmp __cmp)
    {
        // in place: merges neighbours of 1, 2, 4, ... elements.  All of them stay in the ring if cmp throws
        for (size_t __run = 1; __run < __n; __run *= 2) {
            __list_links *__f = __h.__next;
            while (__f != &__h) {
                size_t __left = 0, __right = __run;
                __list_links *__m = __f;
                while (__left != __run && __m != &__h) {
                    __m = __m->__next;
                    ++__left;
                }
                while (__left && __right && __m != &__h) {
                    __list_links *__next = __m->__next;
                    if (__cmp(__of(__m), __of(__f))) {
                        __f->__take(__m, __m);
                        __m = __next;
                        --__right;
                    } else {
                        __f = __f->__next;
                        --__left;
                    }
                }
                while (__right && __m != &__h) {
                    __m = __m->__next;
                    --__right;
                }
                __f = __m;
            }
        }
    }
    void sort()
    {
        sort(less<_Tp>());
    }
    void reverse() noexcept
    {
        __list_links *__m = &__h;
        do {
            __list_links *__next = __m->__next;
            __m->__next = __m->__prev;
            __m->__prev = __next;
            __m = __next;
        } while (__m != &__h);
    }

  private:
    iterator __splice_all(const_iterator __i, list &&__x)
    {
        if (!__x.__n)
            return iterator(__i.__n);
        __list_links *__m = __x.__h.__next;
        splice(__i, __x);
        return iterator(__m);
    }
};
template <class _It, class _Al = allocator<__value_of<_It>>,
          __if_iterator<_It> = 0>
list(_It, _It, _Al = _Al()) -> list<__value_of<_It>, _Al>;

_VXX_RELATION((class _Tp, class _Al), (list<_Tp, _Al>), ==,
              __x.size() == __y.size() && __v1::__same_elements(__x, __y))
_VXX_UNEQUAL((class _Tp, class _Al), (list<_Tp, _Al>))
_VXX_ORDER((class _Tp, class _Al), (list<_Tp, _Al>))
_VXX_SWAP((class _Tp, class _Al), (list<_Tp, _Al>))

// ---- forward_list [forward.list] ----
template <class _Vp> struct __chain_iterator {
    using iterator_category = forward_iterator_tag;
    using value_type = __remove_const(_Vp);
    using difference_type = ptrdiff_t;
    using pointer = _Vp *;
    using reference = _Vp &;
    __chain_link *__n;

    __chain_iterator() noexcept : __n()
    {
    }
    explicit __chain_iterator(__chain_link *__m) noexcept : __n(__m)
    {
    }
    __chain_iterator(
        conditional_t<__is_const(_Vp), __chain_iterator<__remove_const(_Vp)>,
                      __nothing>
            __x) noexcept
        : __n(__x.__n)
    {
    }
    _Vp &operator*() const noexcept
    {
        return static_cast<__node<__chain_link, __remove_const(_Vp)> *>(__n)
            ->__v;
    }
    _Vp *operator->() const noexcept
    {
        return __builtin_addressof(**this);
    }
    __chain_iterator &operator++() noexcept
    {
        __n = __n->__next;
        return *this;
    }
    __chain_iterator operator++(int) noexcept
    {
        __chain_iterator __x = *this;
        __n = __n->__next;
        return __x;
    }
    friend bool operator==(__chain_iterator __x, __chain_iterator __y) noexcept
    {
        return __x.__n == __y.__n;
    }
#if __cplusplus < 202002L
    friend bool operator!=(__chain_iterator __x, __chain_iterator __y) noexcept
    {
        return __x.__n != __y.__n;
    }
#endif
};

template <class _Tp, class _Al = allocator<_Tp>> class forward_list
{
    static_assert(
        __is_same(typename _Al::value_type, _Tp),
        "the allocator is for another type [container.alloc.reqmts]/5");
    using _Node = __node<__chain_link, _Tp>;
    __chain_link __h{nullptr};
    [[__no_unique_address__]] _Al __a;

    template <class... _Args>
    __chain_link *__add(__chain_link *__at, _Args &&...__args)
    {
        __chain_link *__m =
            __v1::__make_node<_Node>(__a, static_cast<_Args &&>(__args)...);
        __m->__next = __at->__next;
        return __at->__next = __m;
    }
    void __drop_after(__chain_link *__at) noexcept
    {
        __chain_link *__m = __at->__next;
        __at->__next = __m->__next;
        __v1::__end_node(__a, static_cast<_Node *>(__m));
    }
    static _Tp &__of(__chain_link *__m) noexcept
    {
        return static_cast<_Node *>(__m)->__v;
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
    using iterator = __chain_iterator<_Tp>;
    using const_iterator = __chain_iterator<const _Tp>;

    // [forward.list.cons]
    forward_list() noexcept(__is_nothrow_constructible(_Al)) : __a()
    {
    }
    explicit forward_list(const _Al &__al) noexcept : __a(__al)
    {
    }
    explicit forward_list(size_t __n, const _Al &__al = _Al())
        : forward_list(__al)
    {
        while (__n--)
            __add(&__h);
    }
    forward_list(size_t __n, const _Tp &__v, const _Al &__al = _Al())
        : forward_list(__al)
    {
        insert_after(before_begin(), __n, __v);
    }
    template <class _It, __if_iterator<_It> = 0>
    forward_list(_It __f, _It __l, const _Al &__al = _Al()) : forward_list(__al)
    {
        insert_after(before_begin(), __f, __l);
    }
    forward_list(initializer_list<_Tp> __l, const _Al &__al = _Al())
        : forward_list(__l.begin(), __l.end(), __al)
    {
    }
    forward_list(const forward_list &__x)
        : forward_list(
              __x.begin(), __x.end(),
              allocator_traits<_Al>::select_on_container_copy_construction(
                  __x.__a))
    {
    }
    forward_list(const forward_list &__x, const __type_identity_t<_Al> &__al)
        : forward_list(__x.begin(), __x.end(), __al)
    {
    }
    forward_list(forward_list &&__x) noexcept
        : __h{__x.__h.__next}, __a(static_cast<_Al &&>(__x.__a))
    {
        __x.__h.__next = nullptr;
    }
    forward_list(forward_list &&__x, const __type_identity_t<_Al> &__al)
        : forward_list(__al)
    {
        __move_from(__x);
    }
    ~forward_list()
    {
        clear();
    }
    forward_list &operator=(const forward_list &__x)
    {
        if (this == __builtin_addressof(__x))
            return *this;
        clear();
        if constexpr (allocator_traits<
                          _Al>::propagate_on_container_copy_assignment::value)
            __a = __x.__a;
        insert_after(before_begin(), __x.begin(), __x.end());
        return *this;
    }
    forward_list &operator=(forward_list &&__x) noexcept(
        allocator_traits<_Al>::is_always_equal::value)
    {
        if (this == __builtin_addressof(__x))
            return *this;
        clear();
        if constexpr (__moves_allocator<_Al>)
            __a = static_cast<_Al &&>(__x.__a);
        __move_from(__x);
        return *this;
    }
    forward_list &operator=(initializer_list<_Tp> __l)
    {
        assign(__l.begin(), __l.end());
        return *this;
    }
    template <class _It, __if_iterator<_It> = 0> void assign(_It __f, _It __l)
    {
        forward_list(__f, __l, __a).swap(*this);
    }
    void assign(size_t __n, const _Tp &__v)
    {
        forward_list(__n, __v, __a).swap(*this);
    }
    void assign(initializer_list<_Tp> __l)
    {
        assign(__l.begin(), __l.end());
    }
    _Al get_allocator() const noexcept
    {
        return __a;
    }

    iterator before_begin() noexcept
    {
        return iterator(&__h);
    }
    const_iterator before_begin() const noexcept
    {
        return const_iterator(const_cast<__chain_link *>(&__h));
    }
    const_iterator cbefore_begin() const noexcept
    {
        return before_begin();
    }
    iterator begin() noexcept
    {
        return iterator(__h.__next);
    }
    const_iterator begin() const noexcept
    {
        return const_iterator(__h.__next);
    }
    const_iterator cbegin() const noexcept
    {
        return begin();
    }
    iterator end() noexcept
    {
        return iterator(nullptr);
    }
    const_iterator end() const noexcept
    {
        return const_iterator(nullptr);
    }
    const_iterator cend() const noexcept
    {
        return end();
    }
    [[nodiscard]] bool empty() const noexcept
    {
        return !__h.__next;
    }
    size_t max_size() const noexcept
    {
        return static_cast<size_t>(__PTRDIFF_MAX__) / sizeof(_Node);
    }
    _Tp &front()
    {
        return __of(__h.__next);
    }
    const _Tp &front() const
    {
        return __of(__h.__next);
    }

    // [forward.list.modifiers]
    template <class... _Args> _Tp &emplace_front(_Args &&...__args)
    {
        return __of(__add(&__h, static_cast<_Args &&>(__args)...));
    }
    void push_front(const _Tp &__v)
    {
        __add(&__h, __v);
    }
    void push_front(_Tp &&__v)
    {
        __add(&__h, static_cast<_Tp &&>(__v));
    }
    void pop_front()
    {
        __drop_after(&__h);
    }
    template <class... _Args>
    iterator emplace_after(const_iterator __i, _Args &&...__args)
    {
        return iterator(__add(__i.__n, static_cast<_Args &&>(__args)...));
    }
    iterator insert_after(const_iterator __i, const _Tp &__v)
    {
        return iterator(__add(__i.__n, __v));
    }
    iterator insert_after(const_iterator __i, _Tp &&__v)
    {
        return iterator(__add(__i.__n, static_cast<_Tp &&>(__v)));
    }
    iterator insert_after(const_iterator __i, size_t __n, const _Tp &__v)
    {
        while (__n--)
            __i.__n = __add(__i.__n, __v);
        return iterator(__i.__n);
    }
    template <class _It, __if_iterator<_It> = 0>
    iterator insert_after(const_iterator __i, _It __f, _It __l)
    {
        for (; __f != __l; ++__f)
            __i.__n = __add(__i.__n, *__f);
        return iterator(__i.__n);
    }
    iterator insert_after(const_iterator __i, initializer_list<_Tp> __l)
    {
        return insert_after(__i, __l.begin(), __l.end());
    }
    iterator erase_after(const_iterator __i)
    {
        __drop_after(__i.__n);
        return iterator(__i.__n->__next);
    }
    iterator erase_after(const_iterator __i, const_iterator __l)
    {
        while (__i.__n->__next != __l.__n)
            __drop_after(__i.__n);
        return iterator(__l.__n);
    }
    void swap(forward_list &__x) noexcept(
        allocator_traits<_Al>::is_always_equal::value)
    {
        __chain_link *__m = __h.__next;
        __h.__next = __x.__h.__next;
        __x.__h.__next = __m;
        if constexpr (allocator_traits<
                          _Al>::propagate_on_container_swap::value) {
            using __v1::swap;
            swap(__a, __x.__a);
        }
    }
    void resize(size_t __n)
    {
        __chain_link *__m = &__h;
        for (; __n && __m->__next; --__n)
            __m = __m->__next;
        while (__m->__next)
            __drop_after(__m);
        for (; __n; --__n)
            __m = __add(__m);
    }
    void resize(size_t __n, const _Tp &__v)
    {
        __chain_link *__m = &__h;
        for (; __n && __m->__next; --__n)
            __m = __m->__next;
        while (__m->__next)
            __drop_after(__m);
        for (; __n; --__n)
            __m = __add(__m, __v);
    }
    void clear() noexcept
    {
        if constexpr (__ends_simply<_Al, _Tp>) {
            __v1::__free_chain(__h.__next);
            __h.__next = nullptr;
        } else {
            while (__h.__next)
                __drop_after(&__h);
        }
    }

    // [forward.list.ops]
    void splice_after(const_iterator __i, forward_list &__x)
    {
        splice_after(__i, __x, __x.before_begin(), __x.end());
    }
    void splice_after(const_iterator __i, forward_list &&__x)
    {
        splice_after(__i, __x);
    }
    void splice_after(const_iterator __i, forward_list &, const_iterator __j)
    {
        __chain_link *__m = __j.__n->__next;
        if (__i.__n == __j.__n || __i.__n == __m)
            return;
        __j.__n->__next = __m->__next;
        __m->__next = __i.__n->__next;
        __i.__n->__next = __m;
    }
    void splice_after(const_iterator __i, forward_list &&__x,
                      const_iterator __j)
    {
        splice_after(__i, __x, __j);
    }
    void splice_after(const_iterator __i, forward_list &, const_iterator __f,
                      const_iterator __l)
    {
        __chain_link *__first = __f.__n->__next;
        if (__first == __l.__n || __i.__n == __f.__n)
            return;
        __chain_link *__last = __first;
        while (__last->__next != __l.__n)
            __last = __last->__next;
        __f.__n->__next = __l.__n;
        __last->__next = __i.__n->__next;
        __i.__n->__next = __first;
    }
    void splice_after(const_iterator __i, forward_list &&__x,
                      const_iterator __f, const_iterator __l)
    {
        splice_after(__i, __x, __f, __l);
    }
    template <class _Pred> __removed remove_if(_Pred __pred)
    {
        size_t __n = 0;
        forward_list __gone(__a);
        for (__chain_link *__m = &__h; __m->__next;)
            if (__pred(__of(__m->__next))) {
                __gone.splice_after(__gone.before_begin(), *this,
                                    const_iterator(__m));
                ++__n;
            } else {
                __m = __m->__next;
            }
        return __removed(__n);
    }
    __removed remove(const _Tp &__v)
    {
        return remove_if([&](const _Tp &__x) -> bool { return __x == __v; });
    }
    template <class _Pred> __removed unique(_Pred __pred)
    {
        size_t __n = 0;
        forward_list __gone(__a);
        for (__chain_link *__m = __h.__next; __m && __m->__next;)
            if (__pred(__of(__m->__next), __of(__m))) {
                __gone.splice_after(__gone.before_begin(), *this,
                                    const_iterator(__m));
                ++__n;
            } else {
                __m = __m->__next;
            }
        return __removed(__n);
    }
    __removed unique()
    {
        return unique(equal_to<_Tp>());
    }
    template <class _Cmp> void merge(forward_list &__x, _Cmp __cmp)
    {
        if (this == __builtin_addressof(__x))
            return;
        __chain_link *__m = &__h;
        for (; __m->__next && __x.__h.__next; __m = __m->__next)
            if (__cmp(__of(__x.__h.__next), __of(__m->__next)))
                splice_after(const_iterator(__m), __x, __x.before_begin());
        if (__x.__h.__next) {
            __m->__next = __x.__h.__next;
            __x.__h.__next = nullptr;
        }
    }
    void merge(forward_list &__x)
    {
        merge(__x, less<_Tp>());
    }
    template <class _Cmp> void merge(forward_list &&__x, _Cmp __cmp)
    {
        merge(__x, static_cast<_Cmp &&>(__cmp));
    }
    void merge(forward_list &&__x)
    {
        merge(__x, less<_Tp>());
    }
    template <class _Cmp> void sort(_Cmp __cmp)
    {
        size_t __n = 0;
        for (__chain_link *__m = __h.__next; __m; __m = __m->__next)
            ++__n;
        __sort(__n, __cmp);
    }
    void sort()
    {
        sort(less<_Tp>());
    }
    void reverse() noexcept
    {
        __chain_link *__m = __h.__next;
        __h.__next = nullptr;
        while (__m) {
            __chain_link *__next = __m->__next;
            __m->__next = __h.__next;
            __h.__next = __m;
            __m = __next;
        }
    }

  private:
    template <class _Cmp> void __sort(size_t __n, _Cmp &__cmp)
    {
        if (__n < 2)
            return;
        __chain_link *__m = &__h;
        for (size_t __i = __n / 2; __i; --__i)
            __m = __m->__next;
        forward_list __x(__a);
        __x.__h.__next = __m->__next;
        __m->__next = nullptr;
        struct __guard {
            forward_list &__to, &__from;
            ~__guard()
            {
                __chain_link *__l = &__to.__h;
                while (__l->__next)
                    __l = __l->__next;
                __l->__next = __from.__h.__next;
                __from.__h.__next = nullptr;
            }
        };
        {
            // (nothing is lost when cmp throws)
            __guard __g{*this, __x};
            __sort(__n / 2, __cmp);
            __x.__sort(__n - __n / 2, __cmp);
            merge(__x, [&](const _Tp &__p, const _Tp &__q) -> bool {
                return __cmp(__p, __q);
            });
        }
    }
    void __move_from(forward_list &__x)
    {
        if (__a == __x.__a) {
            __h.__next = __x.__h.__next;
            __x.__h.__next = nullptr;
            return;
        }
        __chain_link *__m = &__h;
        for (_Tp &__v : __x)
            __m = __add(__m, static_cast<_Tp &&>(__v));
    }
};
template <class _It, class _Al = allocator<__value_of<_It>>,
          __if_iterator<_It> = 0>
forward_list(_It, _It, _Al = _Al()) -> forward_list<__value_of<_It>, _Al>;

_VXX_RELATION((class _Tp, class _Al), (forward_list<_Tp, _Al>), ==,
              __v1::__same_elements(__x, __y))
_VXX_UNEQUAL((class _Tp, class _Al), (forward_list<_Tp, _Al>))
_VXX_ORDER((class _Tp, class _Al), (forward_list<_Tp, _Al>))
_VXX_SWAP((class _Tp, class _Al), (forward_list<_Tp, _Al>))

#if __cplusplus >= 202002L
template <class _Tp, class _Al, class _Pred>
size_t erase_if(list<_Tp, _Al> &__l, _Pred __pred)
{
    return __l.remove_if(__pred);
}
template <class _Tp, class _Al, class _Up>
size_t erase(list<_Tp, _Al> &__l, const _Up &__v)
{
    return __l.remove_if([&](auto &__x) -> bool { return __x == __v; });
}
template <class _Tp, class _Al, class _Pred>
size_t erase_if(forward_list<_Tp, _Al> &__l, _Pred __pred)
{
    return __l.remove_if(__pred);
}
template <class _Tp, class _Al, class _Up>
size_t erase(forward_list<_Tp, _Al> &__l, const _Up &__v)
{
    return __l.remove_if([&](auto &__x) -> bool { return __x == __v; });
}
#endif

// (<memory_resource> has the allocator)
namespace pmr
{
template <class> class polymorphic_allocator;
template <class _Tp> using list = __v1::list<_Tp, polymorphic_allocator<_Tp>>;
template <class _Tp>
using forward_list = __v1::forward_list<_Tp, polymorphic_allocator<_Tp>>;
} // namespace pmr

} // namespace __v1
} // namespace std

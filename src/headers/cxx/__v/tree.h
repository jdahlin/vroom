// <map> and <set> [map.syn], [set.syn]: a red-black tree.
//
// The links and the balance are not templates, and in libv++.a.  One class has what the four containers share.
#pragma once
#include <__v/node.h>

namespace std
{
inline namespace __v1
{

// the end of a tree is its head, which has the root on its left
struct __tree_node;
struct __tree_end {
    __tree_node *__left;
};
struct __tree_node : __tree_end {
    __tree_node *__right;
    __tree_node *__up;
    bool __red;
};
inline __tree_node *__tree_next(__tree_node *__n) noexcept
{
    if (__n->__right) {
        __n = __n->__right;
        while (__n->__left)
            __n = __n->__left;
        return __n;
    }
    while (__n->__up->__left != __n)
        __n = __n->__up;
    return __n->__up;
}
__tree_node *__tree_prev(__tree_node *) noexcept;

struct __tree_place {
    __tree_node *__same; // the element that is there
    __tree_node *__parent;
    bool __on_left;
};
struct __tree_head : __tree_end {
    __tree_node *__first;
    size_t __n;

    __tree_head() noexcept
    {
        __clear();
    }
    __tree_node *__end() noexcept
    {
        return static_cast<__tree_node *>(static_cast<__tree_end *>(this));
    }
    void __clear() noexcept
    {
        __left = nullptr;
        __first = __end();
        __n = 0;
    }
    void __insert(__tree_node *, __tree_place) noexcept;
    __tree_node *__remove(__tree_node *) noexcept; // the next one
    void __take(__tree_head &) noexcept;           // of an empty one
    void __free() noexcept; // gives back nodes that are nothing but storage
};

template <class _Vp> struct __tree_iterator {
    using iterator_category = bidirectional_iterator_tag;
    using value_type = __remove_const(_Vp);
    using difference_type = ptrdiff_t;
    using pointer = _Vp *;
    using reference = _Vp &;
    __tree_node *__n;

    __tree_iterator() noexcept : __n()
    {
    }
    explicit __tree_iterator(__tree_node *__m) noexcept : __n(__m)
    {
    }
    __tree_iterator(
        conditional_t<__is_const(_Vp), __tree_iterator<__remove_const(_Vp)>,
                      __nothing>
            __x) noexcept
        : __n(__x.__n)
    {
    }
    _Vp &operator*() const noexcept
    {
        return static_cast<__node<__tree_node, __remove_const(_Vp)> *>(__n)
            ->__v;
    }
    _Vp *operator->() const noexcept
    {
        return __builtin_addressof(**this);
    }
    __tree_iterator &operator++() noexcept
    {
        __n = __v1::__tree_next(__n);
        return *this;
    }
    __tree_iterator operator++(int) noexcept
    {
        __tree_iterator __x = *this;
        ++*this;
        return __x;
    }
    __tree_iterator &operator--() noexcept
    {
        __n = __v1::__tree_prev(__n);
        return *this;
    }
    __tree_iterator operator--(int) noexcept
    {
        __tree_iterator __x = *this;
        --*this;
        return __x;
    }
    friend bool operator==(__tree_iterator __x, __tree_iterator __y) noexcept
    {
        return __x.__n == __y.__n;
    }
#if __cplusplus < 202002L
    friend bool operator!=(__tree_iterator __x, __tree_iterator __y) noexcept
    {
        return __x.__n != __y.__n;
    }
#endif
};

// _Mapped is void for a set
template <class _Key, class _Mapped> struct __element {
    using type = pair<const _Key, _Mapped>;
};
template <class _Key> struct __element<_Key, void> {
    using type = _Key;
};

template <class _Key, class _Mapped, class _Cmp, class _Al, bool __multi>
class __tree
{
  public:
    using key_type = _Key;
    using value_type = typename __element<_Key, _Mapped>::type;
    using key_compare = _Cmp;
    using allocator_type = _Al;
    using size_type = size_t;
    using difference_type = ptrdiff_t;
    using reference = value_type &;
    using const_reference = const value_type &;
    using pointer = typename allocator_traits<_Al>::pointer;
    using const_pointer = typename allocator_traits<_Al>::const_pointer;
    using const_iterator = __tree_iterator<const value_type>;
    using iterator = conditional_t<__is_void(_Mapped), const_iterator,
                                   __tree_iterator<value_type>>;
    using reverse_iterator = __v1::reverse_iterator<iterator>;
    using const_reverse_iterator = __v1::reverse_iterator<const_iterator>;
    using _Node = __node<__tree_node, value_type>;
    using node_type = __node_handle<_Node, _Key, _Mapped, _Al>;

  private:
    static_assert(
        __is_same(typename _Al::value_type, value_type),
        "the allocator is for another type [container.alloc.reqmts]/5");
    __tree_head __h;
    [[__no_unique_address__]] _Cmp __c;
    [[__no_unique_address__]] _Al __a;
    template <class, class, class, class, bool> friend class __tree;

    static const _Key &__key(const __tree_node *__n) noexcept
    {
        if constexpr (__is_void(_Mapped))
            return static_cast<const _Node *>(__n)->__v;
        else
            return static_cast<const _Node *>(__n)->__v.first;
    }
    __tree_node *__end_of() const noexcept
    {
        return const_cast<__tree_head &>(__h).__end();
    }
    // the first that is not before k; with __past, the first that k is before
    template <bool __past, class _Kx> __tree_node *__bound(const _Kx &__k) const
    {
        __tree_node *__at = __end_of();
        for (__tree_node *__n = __h.__left; __n;) {
            bool __here;
            if constexpr (__past)
                __here = __c(__k, __key(__n));
            else
                __here = !__c(__key(__n), __k);
            if (__here) {
                __at = __n;
                __n = __n->__left;
            } else {
                __n = __n->__right;
            }
        }
        return __at;
    }
    template <class _Kx> __tree_node *__find(const _Kx &__k) const
    {
        __tree_node *__n = __bound<false>(__k);
        return __n != __end_of() && !__c(__k, __key(__n)) ? __n : __end_of();
    }
    // directly before n
    __tree_place __before(__tree_node *__n) const noexcept
    {
        if (!__n->__left)
            return {nullptr, __n, true};
        return {nullptr, __v1::__tree_prev(__n), false};
    }
    template <class _Kx> __tree_place __place(const _Kx &__k) const
    {
        if constexpr (__multi) {
            __tree_place __p{nullptr, __end_of(), true};
            for (__tree_node *__n = __h.__left; __n;) {
                __p.__parent = __n;
                __p.__on_left = __c(__k, __key(__n));
                __n = __p.__on_left ? __n->__left : __n->__right;
            }
            return __p;
        } else {
            // (the last one that k is not before is the only one that can be the same)
            __tree_place __p{nullptr, __end_of(), true};
            __tree_node *__low = nullptr;
            for (__tree_node *__n = __h.__left; __n;) {
                __p.__parent = __n;
                __p.__on_left = __c(__k, __key(__n));
                if (!__p.__on_left)
                    __low = __n;
                __n = __p.__on_left ? __n->__left : __n->__right;
            }
            if (__low && !__c(__key(__low), __k))
                __p.__same = __low;
            return __p;
        }
    }
    // ... when it may be directly before a known one
    __tree_place __place_at(__tree_node *__hint, const _Key &__k) const
    {
        const bool __first = __hint == __h.__first;
        if constexpr (__multi) {
            if (__hint == __end_of() || !__c(__key(__hint), __k)) {
                if (__first || !__c(__k, __key(__v1::__tree_prev(__hint))))
                    return __before(__hint);
                return __place(__k);
            }
            return __before(__bound<false>(__k));
        } else {
            if ((__hint == __end_of() || __c(__k, __key(__hint))) &&
                (__first || __c(__key(__v1::__tree_prev(__hint)), __k)))
                return __before(__hint);
            return __place(__k);
        }
    }
    template <class... _Args> _Node *__make(_Args &&...__args)
    {
        return __v1::__make_node<_Node>(__a, static_cast<_Args &&>(__args)...);
    }
    template <class... _Args>
    pair<iterator, bool> __add(__tree_node *__hint, _Args &&...__args)
    {
        _Node *__n = nullptr;
        const _Key *__k = __v1::__key_in<_Key, value_type>(__args...);
        if (!__k) {
            __n = __make(static_cast<_Args &&>(__args)...);
            __k = __builtin_addressof(__key(__n));
        }
        struct __guard {
            const _Al &__a;
            _Node *__n;
            ~__guard()
            {
                if (__n)
                    __v1::__end_node(__a, __n);
            }
        } __g{__a, __n};
        const __tree_place __p =
            __hint ? __place_at(__hint, *__k) : __place(*__k);
        if (__p.__same)
            return {iterator(__p.__same), false};
        if (!__n)
            __n = __make(static_cast<_Args &&>(__args)...);
        __g.__n = nullptr;
        __h.__insert(__n, __p);
        return {iterator(__n), true};
    }
    void __end_all(__tree_node *__n) noexcept
    {
        while (__n) {
            __end_all(__n->__right);
            __tree_node *__l = __n->__left;
            __v1::__end_node(__a, static_cast<_Node *>(__n));
            __n = __l;
        }
    }
    void __copy(const __tree &__x)
    {
        for (const_iterator __i = __x.begin(); __i != __x.end(); ++__i)
            __h.__insert(__make(*__i), __before(__end_of()));
    }

  public:
    // [associative.reqmts]
    __tree() : __c(), __a()
    {
    }
    explicit __tree(const _Cmp &__cmp, const _Al &__al = _Al())
        : __c(__cmp), __a(__al)
    {
    }
    explicit __tree(const _Al &__al) : __c(), __a(__al)
    {
    }
    __tree(const __tree &__x)
        : __tree(__x.__c,
                 allocator_traits<_Al>::select_on_container_copy_construction(
                     __x.__a))
    {
        __copy(__x);
    }
    __tree(const __tree &__x, const _Al &__al) : __tree(__x.__c, __al)
    {
        __copy(__x);
    }
    __tree(__tree &&__x) noexcept(__is_nothrow_constructible(_Cmp,
                                                             const _Cmp &))
        : __c(__x.__c), __a(static_cast<_Al &&>(__x.__a))
    {
        __h.__take(__x.__h);
    }
    __tree(__tree &&__x, const _Al &__al) : __tree(__x.__c, __al)
    {
        __move_from(__x);
    }
    ~__tree()
    {
        clear();
    }
    __tree &operator=(const __tree &__x)
    {
        if (this == __builtin_addressof(__x))
            return *this;
        clear();
        if constexpr (allocator_traits<
                          _Al>::propagate_on_container_copy_assignment::value)
            __a = __x.__a;
        __c = __x.__c;
        __copy(__x);
        return *this;
    }
    __tree &operator=(__tree &&__x) noexcept(
        allocator_traits<_Al>::is_always_equal::value &&
        __is_nothrow_assignable(_Cmp &, _Cmp &&))
    {
        if (this == __builtin_addressof(__x))
            return *this;
        clear();
        __c = static_cast<_Cmp &&>(__x.__c);
        if constexpr (__moves_allocator<_Al>) {
            __a = static_cast<_Al &&>(__x.__a);
            __h.__take(__x.__h);
        } else {
            __move_from(__x);
        }
        return *this;
    }

    _Al get_allocator() const noexcept
    {
        return __a;
    }
    key_compare key_comp() const
    {
        return __c;
    }
    iterator begin() noexcept
    {
        return iterator(__h.__first);
    }
    const_iterator begin() const noexcept
    {
        return const_iterator(__h.__first);
    }
    const_iterator cbegin() const noexcept
    {
        return begin();
    }
    iterator end() noexcept
    {
        return iterator(__end_of());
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
        return !__h.__n;
    }
    size_t size() const noexcept
    {
        return __h.__n;
    }
    size_t max_size() const noexcept
    {
        return static_cast<size_t>(__PTRDIFF_MAX__) / sizeof(_Node);
    }

    template <class... _Args>
    conditional_t<__multi, iterator, pair<iterator, bool>>
    emplace(_Args &&...__args)
    {
        if constexpr (__multi)
            return __add(nullptr, static_cast<_Args &&>(__args)...).first;
        else
            return __add(nullptr, static_cast<_Args &&>(__args)...);
    }
    template <class... _Args>
    iterator emplace_hint(const_iterator __i, _Args &&...__args)
    {
        return __add(__i.__n, static_cast<_Args &&>(__args)...).first;
    }
    auto insert(const value_type &__v)
    {
        return emplace(__v);
    }
    auto insert(value_type &&__v)
    {
        return emplace(static_cast<value_type &&>(__v));
    }
    template <class _Pair,
              enable_if_t<!__is_void(_Mapped) &&
                              __is_constructible(value_type, _Pair),
                          int> = 0>
    auto insert(_Pair &&__v)
    {
        return emplace(static_cast<_Pair &&>(__v));
    }
    iterator insert(const_iterator __i, const value_type &__v)
    {
        return emplace_hint(__i, __v);
    }
    iterator insert(const_iterator __i, value_type &&__v)
    {
        return emplace_hint(__i, static_cast<value_type &&>(__v));
    }
    template <class _Pair,
              enable_if_t<!__is_void(_Mapped) &&
                              __is_constructible(value_type, _Pair),
                          int> = 0>
    iterator insert(const_iterator __i, _Pair &&__v)
    {
        return emplace_hint(__i, static_cast<_Pair &&>(__v));
    }
    template <class _It, __if_iterator<_It> = 0> void insert(_It __f, _It __l)
    {
        for (; __f != __l; ++__f)
            __add(__end_of(), *__f);
    }
    void insert(initializer_list<value_type> __l)
    {
        insert(__l.begin(), __l.end());
    }

    // [container.node]
    node_type extract(const_iterator __i)
    {
        __h.__remove(__i.__n);
        return node_type(static_cast<_Node *>(__i.__n), __a);
    }
    node_type extract(const _Key &__k)
    {
        __tree_node *__n = __find(__k);
        return __n == __end_of() ? node_type() : extract(const_iterator(__n));
    }
    auto insert(node_type &&__x)
    {
        if constexpr (__multi) {
            if (!__x)
                return end();
            _Node *__n = __x.__give();
            __h.__insert(__n, __place(__key(__n)));
            return iterator(__n);
        } else {
            using _Rp = __node_insertion<iterator, node_type>;
            if (!__x)
                return _Rp{end(), false, node_type()};
            const __tree_place __p = __place(__key(__x.__peek()));
            if (__p.__same)
                return _Rp{iterator(__p.__same), false,
                           static_cast<node_type &&>(__x)};
            _Node *__n = __x.__give();
            __h.__insert(__n, __p);
            return _Rp{iterator(__n), true, node_type()};
        }
    }
    iterator insert(const_iterator __i, node_type &&__x)
    {
        if (!__x)
            return end();
        const __tree_place __p = __place_at(__i.__n, __key(__x.__peek()));
        if (__p.__same)
            return iterator(__p.__same);
        _Node *__n = __x.__give();
        __h.__insert(__n, __p);
        return iterator(__n);
    }
    template <class _Cmp2, bool __multi2>
    void merge(__tree<_Key, _Mapped, _Cmp2, _Al, __multi2> &__x)
    {
        for (__tree_node *__n = __x.__h.__first; __n != __x.__end_of();) {
            __tree_node *__m = __n;
            __n = __v1::__tree_next(__n);
            const __tree_place __p = __place(__key(__m));
            if (!__p.__same) {
                __x.__h.__remove(__m);
                __h.__insert(__m, __p);
            }
        }
    }
    template <class _Cmp2, bool __multi2>
    void merge(__tree<_Key, _Mapped, _Cmp2, _Al, __multi2> &&__x)
    {
        merge(__x);
    }

    iterator erase(const_iterator __i)
    {
        __tree_node *__next = __h.__remove(__i.__n);
        __v1::__end_node(__a, static_cast<_Node *>(__i.__n));
        return iterator(__next);
    }
    iterator erase(iterator __i) __requires(!__is_void(_Mapped))
    {
        return erase(const_iterator(__i));
    }
    iterator erase(const_iterator __f, const_iterator __l)
    {
        while (__f != __l)
            __f = erase(__f);
        return iterator(__l.__n);
    }
    size_t erase(const _Key &__k)
    {
        if constexpr (__multi) {
            const size_t __old = __h.__n;
            __tree_node *__l = __bound<true>(__k);
            erase(const_iterator(__bound<false>(__k)), const_iterator(__l));
            return __old - __h.__n;
        } else {
            __tree_node *__n = __find(__k);
            if (__n == __end_of())
                return 0;
            erase(const_iterator(__n));
            return 1;
        }
    }
    void clear() noexcept
    {
        if (!__h.__n)
            return;
        if constexpr (__ends_simply<_Al, value_type>)
            __h.__free();
        else
            __end_all(__h.__left);
        __h.__clear();
    }
    void
    swap(__tree &__x) noexcept(allocator_traits<_Al>::is_always_equal::value &&
                               is_nothrow_swappable_v<_Cmp>)
    {
        __tree_head __old;
        __old.__take(__h);
        __h.__take(__x.__h);
        __x.__h.__take(__old);
        using __v1::swap;
        swap(__c, __x.__c);
        if constexpr (allocator_traits<_Al>::propagate_on_container_swap::value)
            swap(__a, __x.__a);
    }

    // [associative.reqmts]: the lookups, of the key and of what a transparent comparison takes
    iterator find(const _Key &__k)
    {
        return iterator(__find(__k));
    }
    const_iterator find(const _Key &__k) const
    {
        return const_iterator(__find(__k));
    }
    size_t count(const _Key &__k) const
    {
        if constexpr (__multi)
            return __count(__k);
        else
            return __find(__k) != __end_of();
    }
    bool contains(const _Key &__k) const
    {
        return __find(__k) != __end_of();
    }
    iterator lower_bound(const _Key &__k)
    {
        return iterator(__bound<false>(__k));
    }
    const_iterator lower_bound(const _Key &__k) const
    {
        return const_iterator(__bound<false>(__k));
    }
    iterator upper_bound(const _Key &__k)
    {
        return iterator(__bound<true>(__k));
    }
    const_iterator upper_bound(const _Key &__k) const
    {
        return const_iterator(__bound<true>(__k));
    }
    pair<iterator, iterator> equal_range(const _Key &__k)
    {
        return {lower_bound(__k), upper_bound(__k)};
    }
    pair<const_iterator, const_iterator> equal_range(const _Key &__k) const
    {
        return {lower_bound(__k), upper_bound(__k)};
    }
    template <class _Kx>
    iterator find(const _Kx &__k) __requires(__is_transparent<_Cmp>)
    {
        return iterator(__find(__k));
    }
    template <class _Kx>
    const_iterator find(const _Kx &__k) const __requires(__is_transparent<_Cmp>)
    {
        return const_iterator(__find(__k));
    }
    template <class _Kx>
    size_t count(const _Kx &__k) const __requires(__is_transparent<_Cmp>)
    {
        return __count(__k);
    }
    template <class _Kx>
    bool contains(const _Kx &__k) const __requires(__is_transparent<_Cmp>)
    {
        return __find(__k) != __end_of();
    }
    template <class _Kx>
    iterator lower_bound(const _Kx &__k) __requires(__is_transparent<_Cmp>)
    {
        return iterator(__bound<false>(__k));
    }
    template <class _Kx>
    const_iterator lower_bound(const _Kx &__k) const
        __requires(__is_transparent<_Cmp>)
    {
        return const_iterator(__bound<false>(__k));
    }
    template <class _Kx>
    iterator upper_bound(const _Kx &__k) __requires(__is_transparent<_Cmp>)
    {
        return iterator(__bound<true>(__k));
    }
    template <class _Kx>
    const_iterator upper_bound(const _Kx &__k) const
        __requires(__is_transparent<_Cmp>)
    {
        return const_iterator(__bound<true>(__k));
    }
    template <class _Kx>
    pair<iterator, iterator> equal_range(const _Kx &__k)
        __requires(__is_transparent<_Cmp>)
    {
        return {lower_bound(__k), upper_bound(__k)};
    }
    template <class _Kx>
    pair<const_iterator, const_iterator> equal_range(const _Kx &__k) const
        __requires(__is_transparent<_Cmp>)
    {
        return {lower_bound(__k), upper_bound(__k)};
    }

  private:
    template <class _Kx> size_t __count(const _Kx &__k) const
    {
        size_t __n = 0;
        for (__tree_node *__i = __bound<false>(__k), *__l = __bound<true>(__k);
             __i != __l; __i = __v1::__tree_next(__i))
            ++__n;
        return __n;
    }
    // what x has, whose allocator may be another one
    void __move_from(__tree &__x)
    {
        if (__a == __x.__a) {
            __h.__take(__x.__h);
            return;
        }
        for (iterator __i = __x.begin(); __i != __x.end(); ++__i)
            __h.__insert(__make(static_cast<value_type &&>(
                             const_cast<value_type &>(*__i))),
                         __before(__end_of()));
        __x.clear();
    }

  protected:
    // the element of a key, made of the arguments if there is none [map.modifiers]
    template <class _Kx, class... _Args>
    pair<iterator, bool> __try(__tree_node *__hint, _Kx &&__k,
                               _Args &&...__args)
    {
        const __tree_place __p =
            __hint ? __place_at(__hint, __k) : __place(__k);
        if (__p.__same)
            return {iterator(__p.__same), false};
        _Node *__n;
        if constexpr (__is_plain<_Al>)
            __n = new _Node(0, __key_then(), static_cast<_Kx &&>(__k),
                            static_cast<_Args &&>(__args)...);
        else
            __n = __make(piecewise_construct,
                         tuple<_Kx &&>(static_cast<_Kx &&>(__k)),
                         tuple<_Args &&...>(static_cast<_Args &&>(__args)...));
        __h.__insert(__n, __p);
        return {iterator(__n), true};
    }
};

// the constructors that a container of its own makes of a range and a list
#define _VXX_TREE_CONSTRUCTORS(__name, _Base)                                  \
    using _Base::_Base;                                                        \
    __name() = default;                                                        \
    __name(const __name &) = default;                                          \
    __name(__name &&) = default;                                               \
    __name(const __name &__x, const __type_identity_t<_Al> &__al)              \
        : _Base(__x, __al)                                                     \
    {                                                                          \
    }                                                                          \
    __name(__name &&__x, const __type_identity_t<_Al> &__al)                   \
        : _Base(static_cast<_Base &&>(__x), __al)                              \
    {                                                                          \
    }                                                                          \
    template <class _It, __if_iterator<_It> = 0>                               \
    __name(_It __f, _It __l, const _Cmp &__cmp = _Cmp(),                       \
           const _Al &__al = _Al())                                            \
        : _Base(__cmp, __al)                                                   \
    {                                                                          \
        this->insert(__f, __l);                                                \
    }                                                                          \
    template <class _It, __if_iterator<_It> = 0>                               \
    __name(_It __f, _It __l, const _Al &__al) : _Base(_Cmp(), __al)            \
    {                                                                          \
        this->insert(__f, __l);                                                \
    }                                                                          \
    __name(initializer_list<typename _Base::value_type> __l,                   \
           const _Cmp &__cmp = _Cmp(), const _Al &__al = _Al())                \
        : _Base(__cmp, __al)                                                   \
    {                                                                          \
        this->insert(__l);                                                     \
    }                                                                          \
    __name(initializer_list<typename _Base::value_type> __l, const _Al &__al)  \
        : _Base(_Cmp(), __al)                                                  \
    {                                                                          \
        this->insert(__l);                                                     \
    }                                                                          \
    __name &operator=(const __name &) = default;                               \
    __name &operator=(__name &&) = default;                                    \
    __name &operator=(initializer_list<typename _Base::value_type> __l)        \
    {                                                                          \
        this->clear();                                                         \
        this->insert(__l);                                                     \
        return *this;                                                          \
    }

// [map.value.compare]
template <class _Vp, class _Cmp> class __compare_first
{
    _Cmp __c;

  public:
    explicit __compare_first(_Cmp __cmp) : __c(__cmp)
    {
    }
    bool operator()(const _Vp &__x, const _Vp &__y) const
    {
        return __c(__x.first, __y.first);
    }
};

// what a map and an unordered map do with a key [map.access], [map.modifiers]
#define _VXX_MAP_ACCESS()                                                      \
    _Tp &operator[](const _Key &__k)                                           \
    {                                                                          \
        return this->__try(nullptr, __k).first->second;                        \
    }                                                                          \
    _Tp &operator[](_Key &&__k)                                                \
    {                                                                          \
        return this->__try(nullptr, static_cast<_Key &&>(__k)).first->second;  \
    }                                                                          \
    _Tp &at(const _Key &__k)                                                   \
    {                                                                          \
        auto __i = this->find(__k);                                            \
        if (__i == this->end())                                                \
            __v1::__throw_out_of_range("map::at");                             \
        return __i->second;                                                    \
    }                                                                          \
    const _Tp &at(const _Key &__k) const                                       \
    {                                                                          \
        auto __i = this->find(__k);                                            \
        if (__i == this->end())                                                \
            __v1::__throw_out_of_range("map::at");                             \
        return __i->second;                                                    \
    }                                                                          \
    template <class... _Args>                                                  \
    pair<iterator, bool> try_emplace(const _Key &__k, _Args &&...__args)       \
    {                                                                          \
        return this->__try(nullptr, __k, static_cast<_Args &&>(__args)...);    \
    }                                                                          \
    template <class... _Args>                                                  \
    pair<iterator, bool> try_emplace(_Key &&__k, _Args &&...__args)            \
    {                                                                          \
        return this->__try(nullptr, static_cast<_Key &&>(__k),                 \
                           static_cast<_Args &&>(__args)...);                  \
    }                                                                          \
    template <class... _Args>                                                  \
    iterator try_emplace(const_iterator __i, const _Key &__k,                  \
                         _Args &&...__args)                                    \
    {                                                                          \
        return this->__try(__i.__n, __k, static_cast<_Args &&>(__args)...)     \
            .first;                                                            \
    }                                                                          \
    template <class... _Args>                                                  \
    iterator try_emplace(const_iterator __i, _Key &&__k, _Args &&...__args)    \
    {                                                                          \
        return this                                                            \
            ->__try(__i.__n, static_cast<_Key &&>(__k),                        \
                    static_cast<_Args &&>(__args)...)                          \
            .first;                                                            \
    }                                                                          \
    template <class _Up>                                                       \
    pair<iterator, bool> insert_or_assign(const _Key &__k, _Up &&__v)          \
    {                                                                          \
        auto __r = this->__try(nullptr, __k, static_cast<_Up &&>(__v));        \
        if (!__r.second)                                                       \
            __r.first->second = static_cast<_Up &&>(__v);                      \
        return __r;                                                            \
    }                                                                          \
    template <class _Up>                                                       \
    pair<iterator, bool> insert_or_assign(_Key &&__k, _Up &&__v)               \
    {                                                                          \
        auto __r = this->__try(nullptr, static_cast<_Key &&>(__k),             \
                               static_cast<_Up &&>(__v));                      \
        if (!__r.second)                                                       \
            __r.first->second = static_cast<_Up &&>(__v);                      \
        return __r;                                                            \
    }                                                                          \
    template <class _Up>                                                       \
    iterator insert_or_assign(const_iterator __i, const _Key &__k, _Up &&__v)  \
    {                                                                          \
        auto __r = this->__try(__i.__n, __k, static_cast<_Up &&>(__v));        \
        if (!__r.second)                                                       \
            __r.first->second = static_cast<_Up &&>(__v);                      \
        return __r.first;                                                      \
    }                                                                          \
    template <class _Up>                                                       \
    iterator insert_or_assign(const_iterator __i, _Key &&__k, _Up &&__v)       \
    {                                                                          \
        auto __r = this->__try(__i.__n, static_cast<_Key &&>(__k),             \
                               static_cast<_Up &&>(__v));                      \
        if (!__r.second)                                                       \
            __r.first->second = static_cast<_Up &&>(__v);                      \
        return __r.first;                                                      \
    }

template <class _Key, class _Tp, class _Cmp = less<_Key>,
          class _Al = allocator<pair<const _Key, _Tp>>>
class map : public __tree<_Key, _Tp, _Cmp, _Al, false>
{
    using _Base = __tree<_Key, _Tp, _Cmp, _Al, false>;

  public:
    using mapped_type = _Tp;
    using iterator = typename _Base::iterator;
    using const_iterator = typename _Base::const_iterator;
    using insert_return_type =
        __node_insertion<iterator, typename _Base::node_type>;
    using value_compare = __compare_first<typename _Base::value_type, _Cmp>;
    _VXX_TREE_CONSTRUCTORS(map, _Base)
    value_compare value_comp() const
    {
        return value_compare(this->key_comp());
    }
    _VXX_MAP_ACCESS()
};
template <class _Key, class _Tp, class _Cmp = less<_Key>,
          class _Al = allocator<pair<const _Key, _Tp>>>
class multimap : public __tree<_Key, _Tp, _Cmp, _Al, true>
{
    using _Base = __tree<_Key, _Tp, _Cmp, _Al, true>;

  public:
    using mapped_type = _Tp;
    using value_compare = __compare_first<typename _Base::value_type, _Cmp>;
    _VXX_TREE_CONSTRUCTORS(multimap, _Base)
    value_compare value_comp() const
    {
        return value_compare(this->key_comp());
    }
};
template <class _Key, class _Cmp = less<_Key>, class _Al = allocator<_Key>>
class set : public __tree<_Key, void, _Cmp, _Al, false>
{
    using _Base = __tree<_Key, void, _Cmp, _Al, false>;

  public:
    using value_compare = _Cmp;
    using insert_return_type =
        __node_insertion<typename _Base::iterator, typename _Base::node_type>;
    _VXX_TREE_CONSTRUCTORS(set, _Base)
    value_compare value_comp() const
    {
        return this->key_comp();
    }
};
template <class _Key, class _Cmp = less<_Key>, class _Al = allocator<_Key>>
class multiset : public __tree<_Key, void, _Cmp, _Al, true>
{
    using _Base = __tree<_Key, void, _Cmp, _Al, true>;

  public:
    using value_compare = _Cmp;
    _VXX_TREE_CONSTRUCTORS(multiset, _Base)
    value_compare value_comp() const
    {
        return this->key_comp();
    }
};
#undef _VXX_TREE_CONSTRUCTORS

// [map.cons], [set.cons]: the deduction guides
template <class _Tp, class = void> inline constexpr bool __is_allocator = false;
template <class _Tp>
inline constexpr bool __is_allocator<
    _Tp, void_t<typename _Tp::value_type,
                decltype(declval<_Tp &>().allocate(size_t(1)))>> = true;
template <class _Tp>
using __if_allocator = enable_if_t<__is_allocator<_Tp>, int>;
template <class _Tp>
using __if_function = enable_if_t<!__is_allocator<_Tp>, int>;
template <class _It>
using __first_of = __remove_const(typename __value_of<_It>::first_type);
template <class _It> using __second_of = typename __value_of<_It>::second_type;
#define _VXX_GUIDES(__map, __set)                                              \
    template <class _It, class _Cmp = less<__first_of<_It>>,                   \
              class _Al =                                                      \
                  allocator<pair<const __first_of<_It>, __second_of<_It>>>,    \
              __if_iterator<_It> = 0, __if_function<_Cmp> = 0,                 \
              __if_allocator<_Al> = 0>                                         \
    __map(_It, _It, _Cmp = _Cmp(), _Al = _Al())                                \
        -> __map<__first_of<_It>, __second_of<_It>, _Cmp, _Al>;                \
    template <class _Key, class _Tp, class _Cmp = less<_Key>,                  \
              class _Al = allocator<pair<const _Key, _Tp>>,                    \
              __if_function<_Cmp> = 0, __if_allocator<_Al> = 0>                \
    __map(initializer_list<pair<_Key, _Tp>>, _Cmp = _Cmp(), _Al = _Al())       \
        -> __map<__remove_const(_Key), _Tp, _Cmp, _Al>;                        \
    template <class _It, class _Al, __if_iterator<_It> = 0,                    \
              __if_allocator<_Al> = 0>                                         \
    __map(_It, _It, _Al) -> __map<__first_of<_It>, __second_of<_It>,           \
                                  less<__first_of<_It>>, _Al>;                 \
    template <class _It, class _Cmp = less<__value_of<_It>>,                   \
              class _Al = allocator<__value_of<_It>>, __if_iterator<_It> = 0,  \
              __if_function<_Cmp> = 0, __if_allocator<_Al> = 0>                \
    __set(_It, _It, _Cmp = _Cmp(), _Al = _Al())                                \
        -> __set<__value_of<_It>, _Cmp, _Al>;                                  \
    template <class _Key, class _Cmp = less<_Key>,                             \
              class _Al = allocator<_Key>, __if_function<_Cmp> = 0,            \
              __if_allocator<_Al> = 0>                                         \
    __set(initializer_list<_Key>, _Cmp = _Cmp(), _Al = _Al())                  \
        -> __set<_Key, _Cmp, _Al>;                                             \
    template <class _It, class _Al, __if_iterator<_It> = 0,                    \
              __if_allocator<_Al> = 0>                                         \
    __set(_It, _It, _Al)                                                       \
        -> __set<__value_of<_It>, less<__value_of<_It>>, _Al>;
_VXX_GUIDES(map, set)
_VXX_GUIDES(multimap, multiset)
#undef _VXX_GUIDES

_VXX_RELATION((class _Key, class _Mapped, class _Cmp, class _Al, bool __multi),
              (__tree<_Key, _Mapped, _Cmp, _Al, __multi>), ==,
              __x.size() == __y.size() && __v1::__same_elements(__x, __y))
_VXX_UNEQUAL((class _Key, class _Mapped, class _Cmp, class _Al, bool __multi),
             (__tree<_Key, _Mapped, _Cmp, _Al, __multi>))
_VXX_ORDER((class _Key, class _Mapped, class _Cmp, class _Al, bool __multi),
           (__tree<_Key, _Mapped, _Cmp, _Al, __multi>))
_VXX_SWAP((class _Key, class _Tp, class _Cmp, class _Al),
          (map<_Key, _Tp, _Cmp, _Al>))
_VXX_SWAP((class _Key, class _Tp, class _Cmp, class _Al),
          (multimap<_Key, _Tp, _Cmp, _Al>))
_VXX_SWAP((class _Key, class _Cmp, class _Al), (set<_Key, _Cmp, _Al>))
_VXX_SWAP((class _Key, class _Cmp, class _Al), (multiset<_Key, _Cmp, _Al>))
#if __cplusplus >= 202002L
template <class _Key, class _Mapped, class _Cmp, class _Al, bool __multi,
          class _Pred>
size_t erase_if(__tree<_Key, _Mapped, _Cmp, _Al, __multi> &__t, _Pred __pred)
{
    const size_t __old = __t.size();
    for (auto __i = __t.begin(); __i != __t.end();)
        if (__pred(*__i))
            __i = __t.erase(__i);
        else
            ++__i;
    return __old - __t.size();
}
#endif

// (<memory_resource> has the allocator)
namespace pmr
{
template <class> class polymorphic_allocator;
template <class _Key, class _Tp, class _Less = less<_Key>>
using map =
    __v1::map<_Key, _Tp, _Less, polymorphic_allocator<pair<const _Key, _Tp>>>;
template <class _Key, class _Tp, class _Less = less<_Key>>
using multimap = __v1::multimap<_Key, _Tp, _Less,
                                polymorphic_allocator<pair<const _Key, _Tp>>>;
template <class _Key, class _Less = less<_Key>>
using set = __v1::set<_Key, _Less, polymorphic_allocator<_Key>>;
template <class _Key, class _Less = less<_Key>>
using multiset = __v1::multiset<_Key, _Less, polymorphic_allocator<_Key>>;
} // namespace pmr

} // namespace __v1
} // namespace std

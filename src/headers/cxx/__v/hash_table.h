// <unordered_map> and <unordered_set> [unord.map.syn], [unord.set.syn]: a hash table.
//
// All the elements are one list; a bucket has the address of the link to its first element.  The number of buckets is a
// power of two, and an index is the upper bits of the hash times a constant: a number is its own hash.  The list and the
// buckets are not templates, and in libv++.a.  One class has what the four containers share.
#pragma once
#include <__v/node.h>
#include <__v/hash.h>
#include <__v/tree.h>

namespace std
{
inline namespace __v1
{

struct __hash_link {
    __hash_link *__next;
};
struct __hash_node : __hash_link {
    size_t __hash;
};
inline size_t __bucket_of(size_t __hash, unsigned __shift) noexcept
{
    return (__hash * 0x9e3779b97f4a7c15u) >> __shift;
}
struct __hash_head : __hash_link {
    __hash_link **__buckets = nullptr;
    size_t __n = 0;
    size_t __limit =
        0; // how many elements there are room for before there are more buckets
    unsigned __shift = 64;
    float __load = 1;

    __hash_head() noexcept : __hash_link{nullptr}
    {
    }
    size_t __count() const noexcept
    {
        return __shift == 64 ? 0 : size_t(1) << (64 - __shift);
    }
    __hash_node *__first() const noexcept
    {
        return static_cast<__hash_node *>(__next);
    }
    // the link to n
    __hash_link *__before(__hash_node *__m) const noexcept
    {
        __hash_link *__l = __buckets[__v1::__bucket_of(__m->__hash, __shift)];
        while (__l->__next != __m)
            __l = __l->__next;
        return __l;
    }
    void __insert(__hash_node *, __hash_node *__after) noexcept;
    void __remove(__hash_node *) noexcept;
    void __take(__hash_head &) noexcept; // of one without elements or buckets
    void __clear() noexcept;             // (the nodes are gone)
    void __free() noexcept; // gives back nodes that are nothing but storage
    // the shift for so many buckets, and the change to new ones, which are zero
    unsigned __shift_for(size_t) const noexcept;
    size_t __needed(size_t __elements) const noexcept;
    void __use(__hash_link **, unsigned __shift) noexcept;
    void __rehash(size_t __count); // with operator new's buckets
};

template <class _Vp> struct __hash_iterator {
    using iterator_category = forward_iterator_tag;
    using value_type = __remove_const(_Vp);
    using difference_type = ptrdiff_t;
    using pointer = _Vp *;
    using reference = _Vp &;
    __hash_node *__n;

    __hash_iterator() noexcept : __n()
    {
    }
    explicit __hash_iterator(__hash_node *__m) noexcept : __n(__m)
    {
    }
    __hash_iterator(
        conditional_t<__is_const(_Vp), __hash_iterator<__remove_const(_Vp)>,
                      __nothing>
            __x) noexcept
        : __n(__x.__n)
    {
    }
    _Vp &operator*() const noexcept
    {
        return static_cast<__node<__hash_node, __remove_const(_Vp)> *>(__n)
            ->__v;
    }
    _Vp *operator->() const noexcept
    {
        return __builtin_addressof(**this);
    }
    __hash_iterator &operator++() noexcept
    {
        __n = static_cast<__hash_node *>(__n->__next);
        return *this;
    }
    __hash_iterator operator++(int) noexcept
    {
        __hash_iterator __x = *this;
        ++*this;
        return __x;
    }
    friend bool operator==(__hash_iterator __x, __hash_iterator __y) noexcept
    {
        return __x.__n == __y.__n;
    }
#if __cplusplus < 202002L
    friend bool operator!=(__hash_iterator __x, __hash_iterator __y) noexcept
    {
        return __x.__n != __y.__n;
    }
#endif
};
// ... of one bucket
template <class _Vp> struct __bucket_iterator {
    using iterator_category = forward_iterator_tag;
    using value_type = __remove_const(_Vp);
    using difference_type = ptrdiff_t;
    using pointer = _Vp *;
    using reference = _Vp &;
    __hash_node *__n = nullptr;
    size_t __bucket = 0;
    unsigned __shift = 0;

    __bucket_iterator() noexcept = default;
    __bucket_iterator(__hash_node *__m, size_t __i, unsigned __s) noexcept
        : __n(__m), __bucket(__i), __shift(__s)
    {
    }
    __bucket_iterator(
        const conditional_t<__is_const(_Vp),
                            __bucket_iterator<__remove_const(_Vp)>, __nothing>
            &__x) noexcept
        : __n(__x.__n), __bucket(__x.__bucket), __shift(__x.__shift)
    {
    }
    _Vp &operator*() const noexcept
    {
        return static_cast<__node<__hash_node, __remove_const(_Vp)> *>(__n)
            ->__v;
    }
    _Vp *operator->() const noexcept
    {
        return __builtin_addressof(**this);
    }
    __bucket_iterator &operator++() noexcept
    {
        __n = static_cast<__hash_node *>(__n->__next);
        if (__n && __v1::__bucket_of(__n->__hash, __shift) != __bucket)
            __n = nullptr;
        return *this;
    }
    __bucket_iterator operator++(int) noexcept
    {
        __bucket_iterator __x = *this;
        ++*this;
        return __x;
    }
    friend bool operator==(const __bucket_iterator &__x,
                           const __bucket_iterator &__y) noexcept
    {
        return __x.__n == __y.__n;
    }
#if __cplusplus < 202002L
    friend bool operator!=(const __bucket_iterator &__x,
                           const __bucket_iterator &__y) noexcept
    {
        return __x.__n != __y.__n;
    }
#endif
};

template <class _Key, class _Mapped, class _Hash, class _Eq, class _Al,
          bool __multi>
class __hash_table
{
  public:
    using key_type = _Key;
    using value_type = typename __element<_Key, _Mapped>::type;
    using hasher = _Hash;
    using key_equal = _Eq;
    using allocator_type = _Al;
    using size_type = size_t;
    using difference_type = ptrdiff_t;
    using reference = value_type &;
    using const_reference = const value_type &;
    using pointer = typename allocator_traits<_Al>::pointer;
    using const_pointer = typename allocator_traits<_Al>::const_pointer;
    using const_iterator = __hash_iterator<const value_type>;
    using iterator = conditional_t<__is_void(_Mapped), const_iterator,
                                   __hash_iterator<value_type>>;
    using const_local_iterator = __bucket_iterator<const value_type>;
    using local_iterator =
        conditional_t<__is_void(_Mapped), const_local_iterator,
                      __bucket_iterator<value_type>>;
    using _Node = __node<__hash_node, value_type>;
    using node_type = __node_handle<_Node, _Key, _Mapped, _Al>;

  private:
    static_assert(
        __is_same(typename _Al::value_type, value_type),
        "the allocator is for another type [container.alloc.reqmts]/5");
    __hash_head __h;
    [[__no_unique_address__]] _Hash __f;
    [[__no_unique_address__]] _Eq __e;
    [[__no_unique_address__]] _Al __a;
    template <class, class, class, class, class, bool>
    friend class __hash_table;
    static constexpr bool __any_key =
        __is_transparent<_Hash> && __is_transparent<_Eq>;

    static const _Key &__key(const __hash_node *__n) noexcept
    {
        if constexpr (__is_void(_Mapped))
            return static_cast<const _Node *>(__n)->__v;
        else
            return static_cast<const _Node *>(__n)->__v.first;
    }
    static __hash_node *__after(const __hash_node *__n) noexcept
    {
        return static_cast<__hash_node *>(__n->__next);
    }
    template <class _Kx>
    __hash_node *__find(const _Kx &__k, size_t __hash) const
    {
        if (!__h.__n)
            return nullptr;
        const size_t __b = __v1::__bucket_of(__hash, __h.__shift);
        __hash_link *__l = __h.__buckets[__b];
        if (!__l)
            return nullptr;
        __hash_node *__n = static_cast<__hash_node *>(__l->__next);
        do {
            if (__n->__hash == __hash) {
                if (__e(__key(__n), __k))
                    return __n;
            } else if (__v1::__bucket_of(__n->__hash, __h.__shift) != __b) {
                return nullptr;
            }
            __n = __after(__n);
        } while (__n);
        return nullptr;
    }
    template <class _Kx> __hash_node *__find(const _Kx &__k) const
    {
        return __h.__n ? __find(__k, __f(__k)) : nullptr;
    }
    // past the last that is the same as n, which may be none
    template <class _Kx>
    __hash_node *__past(const _Kx &__k, __hash_node *__n) const
    {
        if constexpr (!__multi) {
            return __n ? __after(__n) : nullptr;
        } else {
            if (!__n)
                return nullptr;
            const size_t __hash = __n->__hash;
            do
                __n = __after(__n);
            while (__n && __n->__hash == __hash && __e(__key(__n), __k));
            return __n;
        }
    }
    void __get_buckets(size_t __count)
    {
        if constexpr (__is_plain<_Al>) {
            __h.__rehash(__count);
        } else {
            const unsigned __s = __h.__shift_for(__count);
            const size_t __size = size_t(1) << (64 - __s);
            __node_allocator<__hash_link *, _Al> __b(__a);
            __hash_link **__new = __v1::__allocate(__b, __size);
            for (size_t __i = 0; __i != __size; ++__i)
                ::new (static_cast<void *>(__new + __i)) __hash_link *(nullptr);
            __give_buckets();
            __h.__use(__new, __s);
        }
    }
    void __give_buckets() noexcept
    {
        if (!__h.__buckets)
            return;
        __node_allocator<__hash_link *, _Al> __b(__a);
        __v1::__deallocate(__b, __h.__buckets, __h.__count());
    }
    void __link(__hash_node *__n, __hash_node *__same)
    {
        if (__h.__n >= __h.__limit)
            __get_buckets(__h.__needed(__h.__n ? 2 * __h.__n : 8));
        __h.__insert(__n, __same);
    }
    template <class... _Args> _Node *__make(_Args &&...__args)
    {
        return __v1::__make_node<_Node>(__a, static_cast<_Args &&>(__args)...);
    }
    struct __guard {
        const _Al &__a;
        _Node *__n;
        ~__guard()
        {
            if (__n)
                __v1::__end_node(__a, __n);
        }
    };
    template <class... _Args> pair<iterator, bool> __add(_Args &&...__args)
    {
        __guard __g{__a, nullptr};
        const _Key *__k = __v1::__key_in<_Key, value_type>(__args...);
        if (!__k) {
            __g.__n = __make(static_cast<_Args &&>(__args)...);
            __k = __builtin_addressof(__key(__g.__n));
        }
        const size_t __hash = __f(*__k);
        __hash_node *__same = __find(*__k, __hash);
        if (!__multi && __same)
            return {iterator(__same), false};
        if (!__g.__n)
            __g.__n = __make(static_cast<_Args &&>(__args)...);
        __g.__n->__hash = __hash;
        __link(__g.__n, __same);
        __hash_node *__n = __g.__n;
        __g.__n = nullptr;
        return {iterator(__n), true};
    }
    void __copy(const __hash_table &__x)
    {
        __h.__load = __x.__h.__load;
        if (!__x.__h.__n)
            return;
        __get_buckets(__h.__needed(__x.__h.__n));
        // (each one before the others, or after the same one: the groups stay together)
        __hash_node *__last = nullptr;
        for (__hash_node *__n = __x.__h.__first(); __n; __n = __after(__n)) {
            _Node *__m = __make(static_cast<_Node *>(__n)->__v);
            __m->__hash = __n->__hash;
            __h.__insert(__m, __last && __last->__hash == __m->__hash
                                  ? __last
                                  : nullptr);
            __last = __m;
        }
    }
    void __move_from(__hash_table &__x)
    {
        if (__a == __x.__a) {
            __h.__take(__x.__h);
            return;
        }
        for (__hash_node *__n = __x.__h.__first(); __n; __n = __after(__n))
            __add(static_cast<value_type &&>(static_cast<_Node *>(__n)->__v));
        __x.clear();
    }

  public:
    // [unord.req]
    __hash_table() : __f(), __e(), __a()
    {
    }
    explicit __hash_table(size_t __n, const _Hash &__hf = _Hash(),
                          const _Eq &__eq = _Eq(), const _Al &__al = _Al())
        : __f(__hf), __e(__eq), __a(__al)
    {
        if (__n)
            __get_buckets(__n);
    }
    __hash_table(size_t __n, const _Al &__al)
        : __hash_table(__n, _Hash(), _Eq(), __al)
    {
    }
    __hash_table(size_t __n, const _Hash &__hf, const _Al &__al)
        : __hash_table(__n, __hf, _Eq(), __al)
    {
    }
    explicit __hash_table(const _Al &__al) : __f(), __e(), __a(__al)
    {
    }
    __hash_table(const __hash_table &__x)
        : __hash_table(
              0, __x.__f, __x.__e,
              allocator_traits<_Al>::select_on_container_copy_construction(
                  __x.__a))
    {
        __copy(__x);
    }
    __hash_table(const __hash_table &__x, const _Al &__al)
        : __hash_table(0, __x.__f, __x.__e, __al)
    {
        __copy(__x);
    }
    __hash_table(__hash_table &&__x) noexcept(
        __is_nothrow_constructible(_Hash, const _Hash &) &&
        __is_nothrow_constructible(_Eq, const _Eq &))
        : __f(__x.__f), __e(__x.__e), __a(static_cast<_Al &&>(__x.__a))
    {
        __h.__take(__x.__h);
    }
    __hash_table(__hash_table &&__x, const _Al &__al)
        : __hash_table(0, __x.__f, __x.__e, __al)
    {
        __move_from(__x);
    }
    ~__hash_table()
    {
        clear();
        __give_buckets();
    }
    __hash_table &operator=(const __hash_table &__x)
    {
        if (this == __builtin_addressof(__x))
            return *this;
        clear();
        if constexpr (allocator_traits<
                          _Al>::propagate_on_container_copy_assignment::value) {
            if (!(__a == __x.__a)) {
                __give_buckets();
                __h = __hash_head();
            }
            __a = __x.__a;
        }
        __f = __x.__f;
        __e = __x.__e;
        __copy(__x);
        return *this;
    }
    __hash_table &operator=(__hash_table &&__x) noexcept(
        allocator_traits<_Al>::is_always_equal::value &&
        __is_nothrow_assignable(_Hash &, _Hash &&) &&
        __is_nothrow_assignable(_Eq &, _Eq &&))
    {
        if (this == __builtin_addressof(__x))
            return *this;
        clear();
        __give_buckets();
        __h = __hash_head();
        __f = static_cast<_Hash &&>(__x.__f);
        __e = static_cast<_Eq &&>(__x.__e);
        if constexpr (__moves_allocator<_Al>) {
            __a = static_cast<_Al &&>(__x.__a);
            __h.__take(__x.__h);
        } else {
            __h.__load = __x.__h.__load;
            __move_from(__x);
        }
        return *this;
    }

    _Al get_allocator() const noexcept
    {
        return __a;
    }
    _Hash hash_function() const
    {
        return __f;
    }
    _Eq key_eq() const
    {
        return __e;
    }
    iterator begin() noexcept
    {
        return iterator(__h.__first());
    }
    const_iterator begin() const noexcept
    {
        return const_iterator(__h.__first());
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
            return __add(static_cast<_Args &&>(__args)...).first;
        else
            return __add(static_cast<_Args &&>(__args)...);
    }
    template <class... _Args>
    iterator emplace_hint(const_iterator, _Args &&...__args)
    {
        return __add(static_cast<_Args &&>(__args)...).first;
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
    iterator insert(const_iterator, const value_type &__v)
    {
        return __add(__v).first;
    }
    iterator insert(const_iterator, value_type &&__v)
    {
        return __add(static_cast<value_type &&>(__v)).first;
    }
    template <class _Pair,
              enable_if_t<!__is_void(_Mapped) &&
                              __is_constructible(value_type, _Pair),
                          int> = 0>
    iterator insert(const_iterator, _Pair &&__v)
    {
        return __add(static_cast<_Pair &&>(__v)).first;
    }
    template <class _It, __if_iterator<_It> = 0> void insert(_It __i, _It __l)
    {
        for (; __i != __l; ++__i)
            __add(*__i);
    }
    void insert(initializer_list<value_type> __l)
    {
        reserve(__h.__n + __l.size());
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
        __hash_node *__n = __find(__k);
        return __n ? extract(const_iterator(__n)) : node_type();
    }
    auto insert(node_type &&__x)
    {
        if constexpr (__multi) {
            return insert(end(), static_cast<node_type &&>(__x));
        } else {
            using _Rp = __node_insertion<iterator, node_type>;
            if (!__x)
                return _Rp{end(), false, node_type()};
            const size_t __hash = __f(__key(__x.__peek()));
            if (__hash_node *__same = __find(__key(__x.__peek()), __hash))
                return _Rp{iterator(__same), false,
                           static_cast<node_type &&>(__x)};
            _Node *__n = __x.__peek();
            __n->__hash = __hash;
            __link(__n, nullptr);
            __x.__give();
            return _Rp{iterator(__n), true, node_type()};
        }
    }
    iterator insert(const_iterator, node_type &&__x)
    {
        if (!__x)
            return end();
        _Node *__n = __x.__peek();
        const size_t __hash = __f(__key(__n));
        __hash_node *__same = __find(__key(__n), __hash);
        if (!__multi && __same)
            return iterator(__same);
        __n->__hash = __hash;
        __link(__n, __same);
        __x.__give();
        return iterator(__n);
    }
    template <class _Hash2, class _Eq2, bool __multi2>
    void merge(__hash_table<_Key, _Mapped, _Hash2, _Eq2, _Al, __multi2> &__x)
    {
        for (__hash_node *__n = __x.__h.__first(); __n;) {
            __hash_node *__m = __n;
            __n = __after(__n);
            const size_t __hash = __f(__key(__m));
            __hash_node *__same = __find(__key(__m), __hash);
            if (!__multi && __same)
                continue;
            __x.__h.__remove(__m);
            __m->__hash = __hash;
            __link(__m, __same);
        }
    }
    template <class _Hash2, class _Eq2, bool __multi2>
    void merge(__hash_table<_Key, _Mapped, _Hash2, _Eq2, _Al, __multi2> &&__x)
    {
        merge(__x);
    }

    iterator erase(const_iterator __i)
    {
        __hash_node *__next = __after(__i.__n);
        __h.__remove(__i.__n);
        __v1::__end_node(__a, static_cast<_Node *>(__i.__n));
        return iterator(__next);
    }
    iterator erase(iterator __i) __requires(!__is_void(_Mapped))
    {
        return erase(const_iterator(__i));
    }
    iterator erase(const_iterator __i, const_iterator __l)
    {
        while (__i != __l)
            __i = erase(__i);
        return iterator(__l.__n);
    }
    size_t erase(const _Key &__k)
    {
        __hash_node *__n = __find(__k);
        if (!__n)
            return 0;
        const size_t __old = __h.__n;
        __hash_node *__l = __past(__k, __n);
        erase(const_iterator(__n), const_iterator(__l));
        return __old - __h.__n;
    }
    void clear() noexcept
    {
        if (!__h.__n)
            return;
        if constexpr (__ends_simply<_Al, value_type>) {
            __h.__free();
        } else {
            for (__hash_node *__n = __h.__first(); __n;) {
                __hash_node *__m = __n;
                __n = __after(__n);
                __v1::__end_node(__a, static_cast<_Node *>(__m));
            }
        }
        __h.__clear();
    }
    void swap(__hash_table &__x) noexcept(
        allocator_traits<_Al>::is_always_equal::value &&
        is_nothrow_swappable_v<_Hash> && is_nothrow_swappable_v<_Eq>)
    {
        __hash_head __old;
        __old.__take(__h);
        __h.__take(__x.__h);
        __x.__h.__take(__old);
        using __v1::swap;
        swap(__f, __x.__f);
        swap(__e, __x.__e);
        if constexpr (allocator_traits<_Al>::propagate_on_container_swap::value)
            swap(__a, __x.__a);
    }

    iterator find(const _Key &__k)
    {
        return iterator(__find(__k));
    }
    const_iterator find(const _Key &__k) const
    {
        return const_iterator(__find(__k));
    }
    bool contains(const _Key &__k) const
    {
        return __find(__k);
    }
    size_t count(const _Key &__k) const
    {
        return __count(__k);
    }
    pair<iterator, iterator> equal_range(const _Key &__k)
    {
        __hash_node *__n = __find(__k);
        return {iterator(__n), iterator(__past(__k, __n))};
    }
    pair<const_iterator, const_iterator> equal_range(const _Key &__k) const
    {
        __hash_node *__n = __find(__k);
        return {const_iterator(__n), const_iterator(__past(__k, __n))};
    }
    template <class _Kx> iterator find(const _Kx &__k) __requires(__any_key)
    {
        return iterator(__find(__k));
    }
    template <class _Kx>
    const_iterator find(const _Kx &__k) const __requires(__any_key)
    {
        return const_iterator(__find(__k));
    }
    template <class _Kx>
    bool contains(const _Kx &__k) const __requires(__any_key)
    {
        return __find(__k);
    }
    template <class _Kx>
    size_t count(const _Kx &__k) const __requires(__any_key)
    {
        return __count(__k);
    }
    template <class _Kx>
    pair<iterator, iterator> equal_range(const _Kx &__k) __requires(__any_key)
    {
        __hash_node *__n = __find(__k);
        return {iterator(__n), iterator(__past(__k, __n))};
    }
    template <class _Kx>
    pair<const_iterator, const_iterator> equal_range(const _Kx &__k) const
        __requires(__any_key)
    {
        __hash_node *__n = __find(__k);
        return {const_iterator(__n), const_iterator(__past(__k, __n))};
    }

    size_t bucket_count() const noexcept
    {
        return __h.__count();
    }
    size_t max_bucket_count() const noexcept
    {
        return size_t(1) << 59;
    }
    size_t bucket(const _Key &__k) const
    {
        return __v1::__bucket_of(__f(__k), __h.__shift);
    }
    size_t bucket_size(size_t __b) const
    {
        size_t __n = 0;
        for (auto __i = begin(__b); __i != end(__b); ++__i)
            ++__n;
        return __n;
    }
    local_iterator begin(size_t __b) noexcept
    {
        return local_iterator(__bucket(__b), __b, __h.__shift);
    }
    const_local_iterator begin(size_t __b) const noexcept
    {
        return const_local_iterator(__bucket(__b), __b, __h.__shift);
    }
    const_local_iterator cbegin(size_t __b) const noexcept
    {
        return begin(__b);
    }
    local_iterator end(size_t) noexcept
    {
        return local_iterator();
    }
    const_local_iterator end(size_t) const noexcept
    {
        return const_local_iterator();
    }
    const_local_iterator cend(size_t) const noexcept
    {
        return const_local_iterator();
    }
    float load_factor() const noexcept
    {
        return __h.__buckets ? static_cast<float>(__h.__n) /
                                   static_cast<float>(__h.__count())
                             : 0;
    }
    float max_load_factor() const noexcept
    {
        return __h.__load;
    }
    void max_load_factor(float __z)
    {
        __h.__load = __z;
        if (__h.__buckets)
            rehash(0);
    }
    void rehash(size_t __n)
    {
        const size_t __least = __h.__needed(__h.__n);
        if (__n < __least)
            __n = __least;
        if (__n)
            __get_buckets(__n);
    }
    void reserve(size_t __n)
    {
        if (__n > __h.__limit)
            __get_buckets(__h.__needed(__n));
    }

  private:
    __hash_node *__bucket(size_t __b) const noexcept
    {
        return __h.__buckets && __h.__buckets[__b]
                   ? static_cast<__hash_node *>(__h.__buckets[__b]->__next)
                   : nullptr;
    }
    template <class _Kx> size_t __count(const _Kx &__k) const
    {
        __hash_node *__n = __find(__k);
        if constexpr (!__multi) {
            return __n != nullptr;
        } else {
            size_t __c = 0;
            for (__hash_node *__l = __past(__k, __n); __n != __l;
                 __n = __after(__n))
                ++__c;
            return __c;
        }
    }

  protected:
    template <class _Kx, class... _Args>
    pair<iterator, bool> __try(__hash_node *, _Kx &&__k, _Args &&...__args)
    {
        const size_t __hash = __f(__k);
        if (__hash_node *__same = __find(__k, __hash))
            return {iterator(__same), false};
        __guard __g{__a, nullptr};
        if constexpr (__is_plain<_Al>)
            __g.__n = new _Node(0, __key_then(), static_cast<_Kx &&>(__k),
                                static_cast<_Args &&>(__args)...);
        else
            __g.__n = __make(
                piecewise_construct, tuple<_Kx &&>(static_cast<_Kx &&>(__k)),
                tuple<_Args &&...>(static_cast<_Args &&>(__args)...));
        _Node *__n = __g.__n;
        __n->__hash = __hash;
        __link(__n, nullptr);
        __g.__n = nullptr;
        return {iterator(__n), true};
    }
};

#define _VXX_HASH_CONSTRUCTORS(__name, _Base)                                  \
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
    __name(_It __i, _It __l, size_t __n = 0, const _Hash &__hf = _Hash(),      \
           const _Eq &__eq = _Eq(), const _Al &__al = _Al())                   \
        : _Base(__n, __hf, __eq, __al)                                         \
    {                                                                          \
        this->insert(__i, __l);                                                \
    }                                                                          \
    template <class _It, __if_iterator<_It> = 0>                               \
    __name(_It __i, _It __l, size_t __n, const _Al &__al) : _Base(__n, __al)   \
    {                                                                          \
        this->insert(__i, __l);                                                \
    }                                                                          \
    __name(initializer_list<typename _Base::value_type> __l, size_t __n = 0,   \
           const _Hash &__hf = _Hash(), const _Eq &__eq = _Eq(),               \
           const _Al &__al = _Al())                                            \
        : _Base(__n, __hf, __eq, __al)                                         \
    {                                                                          \
        this->insert(__l);                                                     \
    }                                                                          \
    __name(initializer_list<typename _Base::value_type> __l, size_t __n,       \
           const _Al &__al)                                                    \
        : _Base(__n, __al)                                                     \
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

template <class _Key, class _Tp, class _Hash = hash<_Key>,
          class _Eq = equal_to<_Key>,
          class _Al = allocator<pair<const _Key, _Tp>>>
class unordered_map : public __hash_table<_Key, _Tp, _Hash, _Eq, _Al, false>
{
    using _Base = __hash_table<_Key, _Tp, _Hash, _Eq, _Al, false>;

  public:
    using mapped_type = _Tp;
    using iterator = typename _Base::iterator;
    using const_iterator = typename _Base::const_iterator;
    using insert_return_type =
        __node_insertion<iterator, typename _Base::node_type>;
    _VXX_HASH_CONSTRUCTORS(unordered_map, _Base)
    _VXX_MAP_ACCESS()
};
template <class _Key, class _Tp, class _Hash = hash<_Key>,
          class _Eq = equal_to<_Key>,
          class _Al = allocator<pair<const _Key, _Tp>>>
class unordered_multimap : public __hash_table<_Key, _Tp, _Hash, _Eq, _Al, true>
{
    using _Base = __hash_table<_Key, _Tp, _Hash, _Eq, _Al, true>;

  public:
    using mapped_type = _Tp;
    _VXX_HASH_CONSTRUCTORS(unordered_multimap, _Base)
};
template <class _Key, class _Hash = hash<_Key>, class _Eq = equal_to<_Key>,
          class _Al = allocator<_Key>>
class unordered_set : public __hash_table<_Key, void, _Hash, _Eq, _Al, false>
{
    using _Base = __hash_table<_Key, void, _Hash, _Eq, _Al, false>;

  public:
    using insert_return_type =
        __node_insertion<typename _Base::iterator, typename _Base::node_type>;
    _VXX_HASH_CONSTRUCTORS(unordered_set, _Base)
};
template <class _Key, class _Hash = hash<_Key>, class _Eq = equal_to<_Key>,
          class _Al = allocator<_Key>>
class unordered_multiset
    : public __hash_table<_Key, void, _Hash, _Eq, _Al, true>
{
    using _Base = __hash_table<_Key, void, _Hash, _Eq, _Al, true>;

  public:
    _VXX_HASH_CONSTRUCTORS(unordered_multiset, _Base)
};
#undef _VXX_HASH_CONSTRUCTORS

// [unord.map.cnstr], [unord.set.cnstr]: the deduction guides
#define _VXX_GUIDES(__map, __set)                                              \
    template <class _It, class _Hash = hash<__first_of<_It>>,                  \
              class _Eq = equal_to<__first_of<_It>>,                           \
              class _Al =                                                      \
                  allocator<pair<const __first_of<_It>, __second_of<_It>>>,    \
              __if_iterator<_It> = 0>                                          \
    __map(_It, _It, size_t = 0, _Hash = _Hash(), _Eq = _Eq(), _Al = _Al())     \
        -> __map<__first_of<_It>, __second_of<_It>, _Hash, _Eq, _Al>;          \
    template <class _Key, class _Tp, class _Hash = hash<_Key>,                 \
              class _Eq = equal_to<_Key>,                                      \
              class _Al = allocator<pair<const _Key, _Tp>>>                    \
    __map(initializer_list<pair<_Key, _Tp>>, size_t = 0, _Hash = _Hash(),      \
          _Eq = _Eq(), _Al = _Al())                                            \
        -> __map<__remove_const(_Key), _Tp, _Hash, _Eq, _Al>;                  \
    template <class _It, class _Hash = hash<__value_of<_It>>,                  \
              class _Eq = equal_to<__value_of<_It>>,                           \
              class _Al = allocator<__value_of<_It>>, __if_iterator<_It> = 0>  \
    __set(_It, _It, size_t = 0, _Hash = _Hash(), _Eq = _Eq(), _Al = _Al())     \
        -> __set<__value_of<_It>, _Hash, _Eq, _Al>;                            \
    template <class _Key, class _Hash = hash<_Key>,                            \
              class _Eq = equal_to<_Key>, class _Al = allocator<_Key>>         \
    __set(initializer_list<_Key>, size_t = 0, _Hash = _Hash(), _Eq = _Eq(),    \
          _Al = _Al()) -> __set<_Key, _Hash, _Eq, _Al>;
_VXX_GUIDES(unordered_map, unordered_set)
_VXX_GUIDES(unordered_multimap, unordered_multiset)
#undef _VXX_GUIDES

// [unord.req]/12: the same elements, each group in any order
template <class _Key, class _Mapped, class _Hash, class _Eq, class _Al,
          bool __multi>
bool operator==(
    const __hash_table<_Key, _Mapped, _Hash, _Eq, _Al, __multi> &__x,
    const __hash_table<_Key, _Mapped, _Hash, _Eq, _Al, __multi> &__y)
{
    if (__x.size() != __y.size())
        return false;
    for (auto __i = __x.begin(); __i != __x.end();) {
        const _Key *__k;
        if constexpr (__is_void(_Mapped))
            __k = __builtin_addressof(*__i);
        else
            __k = __builtin_addressof((*__i).first);
        if constexpr (!__multi) {
            auto __j = __y.find(*__k);
            if (__j == __y.end() || !(*__i == *__j))
                return false;
            ++__i;
        } else {
            const auto __r = __x.equal_range(*__k), __s = __y.equal_range(*__k);
            if (__x.count(*__k) != __y.count(*__k))
                return false;
            // as many that are the same as each one in both
            for (auto __a = __r.first; __a != __r.second; ++__a) {
                ptrdiff_t __more = 0;
                for (auto __b = __r.first; __b != __r.second; ++__b)
                    __more += static_cast<bool>(*__a == *__b);
                for (auto __b = __s.first; __b != __s.second; ++__b)
                    __more -= static_cast<bool>(*__a == *__b);
                if (__more)
                    return false;
            }
            __i = __r.second;
        }
    }
    return true;
}
_VXX_UNEQUAL((class _Key, class _Mapped, class _Hash, class _Eq, class _Al,
              bool __multi),
             (__hash_table<_Key, _Mapped, _Hash, _Eq, _Al, __multi>))
_VXX_SWAP((class _Key, class _Tp, class _Hash, class _Eq, class _Al),
          (unordered_map<_Key, _Tp, _Hash, _Eq, _Al>))
_VXX_SWAP((class _Key, class _Tp, class _Hash, class _Eq, class _Al),
          (unordered_multimap<_Key, _Tp, _Hash, _Eq, _Al>))
_VXX_SWAP((class _Key, class _Hash, class _Eq, class _Al),
          (unordered_set<_Key, _Hash, _Eq, _Al>))
_VXX_SWAP((class _Key, class _Hash, class _Eq, class _Al),
          (unordered_multiset<_Key, _Hash, _Eq, _Al>))
#if __cplusplus >= 202002L
template <class _Key, class _Mapped, class _Hash, class _Eq, class _Al,
          bool __multi, class _Pred>
size_t erase_if(__hash_table<_Key, _Mapped, _Hash, _Eq, _Al, __multi> &__t,
                _Pred __pred)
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
template <class _Key, class _Tp, class _Hash = hash<_Key>,
          class _Eq = equal_to<_Key>>
using unordered_map =
    __v1::unordered_map<_Key, _Tp, _Hash, _Eq,
                        polymorphic_allocator<pair<const _Key, _Tp>>>;
template <class _Key, class _Tp, class _Hash = hash<_Key>,
          class _Eq = equal_to<_Key>>
using unordered_multimap =
    __v1::unordered_multimap<_Key, _Tp, _Hash, _Eq,
                             polymorphic_allocator<pair<const _Key, _Tp>>>;
template <class _Key, class _Hash = hash<_Key>, class _Eq = equal_to<_Key>>
using unordered_set =
    __v1::unordered_set<_Key, _Hash, _Eq, polymorphic_allocator<_Key>>;
template <class _Key, class _Hash = hash<_Key>, class _Eq = equal_to<_Key>>
using unordered_multiset =
    __v1::unordered_multiset<_Key, _Hash, _Eq, polymorphic_allocator<_Key>>;
} // namespace pmr

} // namespace __v1
} // namespace std

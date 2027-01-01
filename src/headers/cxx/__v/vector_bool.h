// vector<bool> [vector.bool].  Part of <vector>.  The bits past the last one are zero or not.
#pragma once
#include <__v/bits.h>

namespace std
{
inline namespace __v1
{

template <class _Al> class vector<bool, _Al>
{
    using _Words =
        typename allocator_traits<_Al>::template rebind_alloc<__word>;
    __word *__w = nullptr;
    size_t __n = 0;
    size_t __words = 0;
    [[__no_unique_address__]] _Al __a;

    static constexpr size_t __words_for(size_t __bits) noexcept
    {
        return (__bits + __word_bits - 1) / __word_bits;
    }
    _VXX_CONSTEXPR20 void __free() noexcept
    {
        if (__words) {
            _Words __b(__a);
            __v1::__deallocate(__b, __w, __words);
        }
        __w = nullptr;
        __n = __words = 0;
    }
    // room for more bits at the end
    _VXX_CONSTEXPR20 void __more(size_t __bits)
    {
        if (__n + __bits > capacity())
            reserve(__v1::__grown(__n, __bits, max_size()));
    }
    _VXX_CONSTEXPR20 void __fill(size_t __f, size_t __l, bool __b) noexcept
    {
        while (__f != __l) {
            size_t __some = __word_bits - __f % __word_bits;
            if (__some > __l - __f)
                __some = __l - __f;
            const __word __mask = (~__word(0) >> (__word_bits - __some))
                                  << __f % __word_bits;
            if (__b)
                __w[__f / __word_bits] |= __mask;
            else
                __w[__f / __word_bits] &= ~__mask;
            __f += __some;
        }
    }
    // moves [i, n) up, and leaves the bits between
    _VXX_CONSTEXPR20 void __open(size_t __i, size_t __bits)
    {
        __more(__bits);
        for (size_t __k = __n; __k != __i;) {
            --__k;
            __bit_reference(__w, __k + __bits) =
                static_cast<bool>(__bit_reference(__w, __k));
        }
        __n += __bits;
    }
    _VXX_CONSTEXPR20 void __copy(const vector &__x)
    {
        reserve(__x.__n);
        for (size_t __i = 0; __i != __words_for(__x.__n); ++__i)
            __w[__i] = __x.__w[__i];
        __n = __x.__n;
    }
    _VXX_CONSTEXPR20 void __take(vector &__x) noexcept
    {
        __w = __x.__w;
        __n = __x.__n;
        __words = __x.__words;
        __x.__w = nullptr;
        __x.__n = __x.__words = 0;
    }

  public:
    using value_type = bool;
    using allocator_type = _Al;
    using reference = __bit_reference;
    using const_reference = bool;
    using size_type = size_t;
    using difference_type = ptrdiff_t;
    using iterator = __bit_iterator<false>;
    using const_iterator = __bit_iterator<true>;
    using pointer = void;
    using const_pointer = void;
    using reverse_iterator = __v1::reverse_iterator<iterator>;
    using const_reverse_iterator = __v1::reverse_iterator<const_iterator>;

    _VXX_CONSTEXPR20 vector() noexcept(__is_nothrow_constructible(_Al)) : __a()
    {
    }
    _VXX_CONSTEXPR20 explicit vector(const _Al &__al) noexcept : __a(__al)
    {
    }
    _VXX_CONSTEXPR20 explicit vector(size_t __count, const _Al &__al = _Al())
        : vector(__count, false, __al)
    {
    }
    _VXX_CONSTEXPR20 vector(size_t __count, const bool &__v,
                            const _Al &__al = _Al())
        : vector(__al)
    {
        resize(__count, __v);
    }
    template <class _It, __if_iterator<_It> = 0>
    _VXX_CONSTEXPR20 vector(_It __f, _It __l, const _Al &__al = _Al())
        : vector(__al)
    {
        for (; __f != __l; ++__f)
            push_back(*__f);
    }
    _VXX_CONSTEXPR20 vector(initializer_list<bool> __l, const _Al &__al = _Al())
        : vector(__l.begin(), __l.end(), __al)
    {
    }
    _VXX_CONSTEXPR20 vector(const vector &__x)
        : vector(allocator_traits<_Al>::select_on_container_copy_construction(
              __x.__a))
    {
        __copy(__x);
    }
    _VXX_CONSTEXPR20 vector(const vector &__x,
                            const __type_identity_t<_Al> &__al)
        : vector(__al)
    {
        __copy(__x);
    }
    _VXX_CONSTEXPR20 vector(vector &&__x) noexcept
        : __a(static_cast<_Al &&>(__x.__a))
    {
        __take(__x);
    }
    _VXX_CONSTEXPR20 vector(vector &&__x, const __type_identity_t<_Al> &__al)
        : vector(__al)
    {
        if (__a == __x.__a)
            __take(__x);
        else
            __copy(__x);
    }
    _VXX_CONSTEXPR20 ~vector()
    {
        __free();
    }
    _VXX_CONSTEXPR20 vector &operator=(const vector &__x)
    {
        if (this == __builtin_addressof(__x))
            return *this;
        if constexpr (allocator_traits<
                          _Al>::propagate_on_container_copy_assignment::value) {
            if (!(__a == __x.__a))
                __free();
            __a = __x.__a;
        }
        __n = 0;
        __copy(__x);
        return *this;
    }
    _VXX_CONSTEXPR20 vector &operator=(vector &&__x) noexcept(
        allocator_traits<_Al>::is_always_equal::value)
    {
        if (this == __builtin_addressof(__x))
            return *this;
        if (__moves_allocator<_Al> || __a == __x.__a) {
            __free();
            if constexpr (__moves_allocator<_Al>)
                __a = static_cast<_Al &&>(__x.__a);
            __take(__x);
        } else {
            __n = 0;
            __copy(__x);
        }
        return *this;
    }
    _VXX_CONSTEXPR20 vector &operator=(initializer_list<bool> __l)
    {
        assign(__l.begin(), __l.end());
        return *this;
    }
    template <class _It, __if_iterator<_It> = 0>
    _VXX_CONSTEXPR20 void assign(_It __f, _It __l)
    {
        __n = 0;
        for (; __f != __l; ++__f)
            push_back(*__f);
    }
    _VXX_CONSTEXPR20 void assign(size_t __count, const bool &__v)
    {
        const bool __b = __v;
        __n = 0;
        resize(__count, __b);
    }
    _VXX_CONSTEXPR20 void assign(initializer_list<bool> __l)
    {
        assign(__l.begin(), __l.end());
    }
    _VXX_CONSTEXPR20 _Al get_allocator() const noexcept
    {
        return __a;
    }

    _VXX_CONSTEXPR20 iterator begin() noexcept
    {
        return {__w, 0};
    }
    _VXX_CONSTEXPR20 const_iterator begin() const noexcept
    {
        return {__w, 0};
    }
    _VXX_CONSTEXPR20 const_iterator cbegin() const noexcept
    {
        return {__w, 0};
    }
    _VXX_CONSTEXPR20 iterator end() noexcept
    {
        return {__w, __n};
    }
    _VXX_CONSTEXPR20 const_iterator end() const noexcept
    {
        return {__w, __n};
    }
    _VXX_CONSTEXPR20 const_iterator cend() const noexcept
    {
        return {__w, __n};
    }
    _VXX_CONSTEXPR20 reverse_iterator rbegin() noexcept
    {
        return reverse_iterator(end());
    }
    _VXX_CONSTEXPR20 const_reverse_iterator rbegin() const noexcept
    {
        return const_reverse_iterator(end());
    }
    _VXX_CONSTEXPR20 const_reverse_iterator crbegin() const noexcept
    {
        return rbegin();
    }
    _VXX_CONSTEXPR20 reverse_iterator rend() noexcept
    {
        return reverse_iterator(begin());
    }
    _VXX_CONSTEXPR20 const_reverse_iterator rend() const noexcept
    {
        return const_reverse_iterator(begin());
    }
    _VXX_CONSTEXPR20 const_reverse_iterator crend() const noexcept
    {
        return rend();
    }
    [[nodiscard]] _VXX_CONSTEXPR20 bool empty() const noexcept
    {
        return !__n;
    }
    _VXX_CONSTEXPR20 size_t size() const noexcept
    {
        return __n;
    }
    _VXX_CONSTEXPR20 size_t max_size() const noexcept
    {
        return static_cast<size_t>(__PTRDIFF_MAX__) - __word_bits;
    }
    _VXX_CONSTEXPR20 size_t capacity() const noexcept
    {
        return __words * __word_bits;
    }
    _VXX_CONSTEXPR20 void reserve(size_t __bits)
    {
        if (__bits <= capacity())
            return;
        if (__bits > max_size())
            __v1::__throw_length_error("a container of too many elements");
        _Words __b(__a);
        const size_t __count = __words_for(__bits);
        __word *__to = __v1::__allocate(__b, __count);
        for (size_t __i = 0; __i != __count; ++__i)
            __v1::__construct(__b, __to + __i,
                              __i < __words ? __w[__i] : __word(0));
        if (__words)
            __v1::__deallocate(__b, __w, __words);
        __w = __to;
        __words = __count;
    }
    _VXX_CONSTEXPR20 void shrink_to_fit()
    {
        if (__words != __words_for(__n)) {
            vector __x(*this, __a);
            swap(__x);
        }
    }
    _VXX_CONSTEXPR20 void resize(size_t __count, bool __b = false)
    {
        if (__count > __n) {
            __more(__count - __n);
            __fill(__n, __count, __b);
        }
        __n = __count;
    }

    _VXX_CONSTEXPR20 reference operator[](size_t __i)
    {
        return {__w, __i};
    }
    _VXX_CONSTEXPR20 bool operator[](size_t __i) const
    {
        return __w[__i / __word_bits] >> __i % __word_bits & 1;
    }
    _VXX_CONSTEXPR20 reference at(size_t __i)
    {
        if (__i >= __n)
            __v1::__throw_out_of_range("vector::at");
        return {__w, __i};
    }
    _VXX_CONSTEXPR20 bool at(size_t __i) const
    {
        if (__i >= __n)
            __v1::__throw_out_of_range("vector::at");
        return (*this)[__i];
    }
    _VXX_CONSTEXPR20 reference front()
    {
        return {__w, 0};
    }
    _VXX_CONSTEXPR20 bool front() const
    {
        return (*this)[0];
    }
    _VXX_CONSTEXPR20 reference back()
    {
        return {__w, __n - 1};
    }
    _VXX_CONSTEXPR20 bool back() const
    {
        return (*this)[__n - 1];
    }

    _VXX_CONSTEXPR20 void push_back(const bool &__v)
    {
        const bool __b = __v;
        if (__n == capacity())
            __more(1);
        __bit_reference(__w, __n++) = __b;
    }
    template <class... _Args>
    _VXX_CONSTEXPR20 reference emplace_back(_Args &&...__args)
    {
        push_back(bool(static_cast<_Args &&>(__args)...));
        return back();
    }
    _VXX_CONSTEXPR20 void pop_back()
    {
        --__n;
    }
    template <class... _Args>
    _VXX_CONSTEXPR20 iterator emplace(const_iterator __p, _Args &&...__args)
    {
        return insert(__p, bool(static_cast<_Args &&>(__args)...));
    }
    _VXX_CONSTEXPR20 iterator insert(const_iterator __p, const bool &__v)
    {
        return insert(__p, 1, __v);
    }
    _VXX_CONSTEXPR20 iterator insert(const_iterator __p, size_t __count,
                                     const bool &__v)
    {
        const bool __b = __v;
        __open(__p.__i, __count);
        __fill(__p.__i, __p.__i + __count, __b);
        return {__w, __p.__i};
    }
    template <class _It, __if_iterator<_It> = 0>
    _VXX_CONSTEXPR20 iterator insert(const_iterator __p, _It __f, _It __l)
    {
        const vector __x(__f, __l, __a);
        __open(__p.__i, __x.__n);
        __v1::__copy_bits(__x.__w, 0, __x.__n, __w, __p.__i);
        return {__w, __p.__i};
    }
    _VXX_CONSTEXPR20 iterator insert(const_iterator __p,
                                     initializer_list<bool> __l)
    {
        return insert(__p, __l.begin(), __l.end());
    }
    _VXX_CONSTEXPR20 iterator erase(const_iterator __p)
    {
        return erase(__p, __p + 1);
    }
    _VXX_CONSTEXPR20 iterator erase(const_iterator __f, const_iterator __l)
    {
        for (size_t __i = __l.__i, __to = __f.__i; __i != __n;
             (void)++__i, ++__to)
            __bit_reference(__w, __to) =
                static_cast<bool>(__bit_reference(__w, __i));
        __n -= __l.__i - __f.__i;
        return {__w, __f.__i};
    }
    _VXX_CONSTEXPR20 void
    swap(vector &__x) noexcept(allocator_traits<_Al>::is_always_equal::value)
    {
        __v1::swap(__w, __x.__w);
        __v1::swap(__n, __x.__n);
        __v1::swap(__words, __x.__words);
        if constexpr (allocator_traits<
                          _Al>::propagate_on_container_swap::value) {
            using __v1::swap;
            swap(__a, __x.__a);
        }
    }
    static _VXX_CONSTEXPR20 void swap(reference __x, reference __y) noexcept
    {
        const bool __b = __x;
        __x = static_cast<bool>(__y);
        __y = __b;
    }
    _VXX_CONSTEXPR20 void flip() noexcept
    {
        for (size_t __i = 0; __i != __words_for(__n); ++__i)
            __w[__i] = ~__w[__i];
    }
    _VXX_CONSTEXPR20 void clear() noexcept
    {
        __n = 0;
    }
    _VXX_CONSTEXPR20 size_t __hashed() const noexcept
    {
        size_t __h = __n;
        for (size_t __i = 0; __i != __words_for(__n); ++__i) {
            __word __x = __w[__i];
            if (__i == __n / __word_bits)
                __x &= (__word(1) << __n % __word_bits) - 1;
            __h = (__h ^ __x) * 0x9e3779b97f4a7c15u;
            __h ^= __h >> 32;
        }
        return __h;
    }
};
template <class _Al> struct hash<vector<bool, _Al>> {
    _VXX_CONSTEXPR20 size_t
    operator()(const vector<bool, _Al> &__x) const noexcept
    {
        return __x.__hashed();
    }
};

} // namespace __v1
} // namespace std

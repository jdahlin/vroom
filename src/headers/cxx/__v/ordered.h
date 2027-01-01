// The algorithms that compare with < or with a program's function object, read twice by algorithm.h: each form does its
// work itself, where one that called the other would be two instantiations for each use.
//
//   _VXX_CMP       the comparison's template parameter, after the others
//   _VXX_LESS      its function parameter
//   _VXX_PASS      ... as an argument
//   _VXX_LT(a, b)  a < b

// [alg.min.max]
template <class _Tp _VXX_CMP>
[[nodiscard]] constexpr const _Tp &min(const _Tp &__a, const _Tp &__b _VXX_LESS)
{
    return _VXX_LT(__b, __a) ? __b : __a;
}
template <class _Tp _VXX_CMP>
[[nodiscard]] constexpr const _Tp &max(const _Tp &__a, const _Tp &__b _VXX_LESS)
{
    return _VXX_LT(__a, __b) ? __b : __a;
}
template <class _Tp _VXX_CMP>
[[nodiscard]] constexpr pair<const _Tp &, const _Tp &>
minmax(const _Tp &__a, const _Tp &__b _VXX_LESS)
{
    if (_VXX_LT(__b, __a))
        return {__b, __a};
    return {__a, __b};
}
template <class _It _VXX_CMP>
[[nodiscard]] constexpr _It min_element(_It __first, _It __last _VXX_LESS)
{
    _It __best = __first;
    if (__first != __last)
        while (++__first != __last)
            if (_VXX_LT(*__first, *__best))
                __best = __first;
    return __best;
}
template <class _It _VXX_CMP>
[[nodiscard]] constexpr _It max_element(_It __first, _It __last _VXX_LESS)
{
    _It __best = __first;
    if (__first != __last)
        while (++__first != __last)
            if (_VXX_LT(*__best, *__first))
                __best = __first;
    return __best;
}
template <class _It _VXX_CMP>
[[nodiscard]] constexpr pair<_It, _It> minmax_element(_It __first,
                                                      _It __last _VXX_LESS)
{
    pair<_It, _It> __r(__first, __first);
    if (__first == __last)
        return __r;
    // (three comparisons for two elements [alg.min.max]/35)
    while (++__first != __last) {
        _It __one = __first;
        if (++__first == __last) {
            if (_VXX_LT(*__one, *__r.first))
                __r.first = __one;
            else if (!(_VXX_LT(*__one, *__r.second)))
                __r.second = __one;
            break;
        }
        _It __low = __one, __high = __first;
        if (_VXX_LT(*__first, *__one)) {
            __low = __first;
            __high = __one;
        }
        if (_VXX_LT(*__low, *__r.first))
            __r.first = __low;
        if (!(_VXX_LT(*__high, *__r.second)))
            __r.second = __high;
    }
    return __r;
}
template <class _Tp _VXX_CMP>
[[nodiscard]] constexpr _Tp min(initializer_list<_Tp> __l _VXX_LESS)
{
    const _Tp *__best = __l.begin();
    for (const _Tp *__p = __best + 1; __p < __l.end(); ++__p)
        if (_VXX_LT(*__p, *__best))
            __best = __p;
    return *__best;
}
template <class _Tp _VXX_CMP>
[[nodiscard]] constexpr _Tp max(initializer_list<_Tp> __l _VXX_LESS)
{
    const _Tp *__best = __l.begin();
    for (const _Tp *__p = __best + 1; __p < __l.end(); ++__p)
        if (_VXX_LT(*__best, *__p))
            __best = __p;
    return *__best;
}
template <class _Tp _VXX_CMP>
[[nodiscard]] constexpr pair<_Tp, _Tp>
minmax(initializer_list<_Tp> __l _VXX_LESS)
{
    const auto __r = __v1::minmax_element(__l.begin(), __l.end() _VXX_PASS);
    return {*__r.first, *__r.second};
}
template <class _Tp _VXX_CMP>
[[nodiscard]] constexpr const _Tp &clamp(const _Tp &__v, const _Tp &__low,
                                         const _Tp &__high _VXX_LESS)
{
    return _VXX_LT(__v, __low) ? __low : _VXX_LT(__high, __v) ? __high : __v;
}

// [alg.binary.search]
template <class _It, class _Tp _VXX_CMP>
[[nodiscard]] _VXX_CONSTEXPR20 _It lower_bound(_It __first, _It __last,
                                               const _Tp &__v _VXX_LESS)
{
    for (auto __n = __v1::distance(__first, __last); __n > 0;) {
        const auto __half = __n / 2;
        _It __mid = __first;
        __v1::advance(__mid, __half);
        if (_VXX_LT(*__mid, __v)) {
            __first = ++__mid;
            __n -= __half + 1;
        } else {
            __n = __half;
        }
    }
    return __first;
}
template <class _It, class _Tp _VXX_CMP>
[[nodiscard]] _VXX_CONSTEXPR20 _It upper_bound(_It __first, _It __last,
                                               const _Tp &__v _VXX_LESS)
{
    for (auto __n = __v1::distance(__first, __last); __n > 0;) {
        const auto __half = __n / 2;
        _It __mid = __first;
        __v1::advance(__mid, __half);
        if (_VXX_LT(__v, *__mid)) {
            __n = __half;
        } else {
            __first = ++__mid;
            __n -= __half + 1;
        }
    }
    return __first;
}
template <class _It, class _Tp _VXX_CMP>
[[nodiscard]] _VXX_CONSTEXPR20 pair<_It, _It>
equal_range(_It __first, _It __last, const _Tp &__v _VXX_LESS)
{
    _It __low = __v1::lower_bound(__first, __last, __v _VXX_PASS);
    return {__low, __v1::upper_bound(__low, __last, __v _VXX_PASS)};
}
template <class _It, class _Tp _VXX_CMP>
[[nodiscard]] _VXX_CONSTEXPR20 bool binary_search(_It __first, _It __last,
                                                  const _Tp &__v _VXX_LESS)
{
    __first = __v1::lower_bound(__first, __last, __v _VXX_PASS);
    return __first != __last && !(_VXX_LT(__v, *__first));
}

// [alg.sorting]
template <class _It _VXX_CMP>
[[nodiscard]] _VXX_CONSTEXPR20 _It is_sorted_until(_It __first,
                                                   _It __last _VXX_LESS)
{
    if (__first == __last)
        return __last;
    for (_It __next = __first; ++__next != __last; __first = __next)
        if (_VXX_LT(*__next, *__first))
            return __next;
    return __last;
}
template <class _It _VXX_CMP>
[[nodiscard]] _VXX_CONSTEXPR20 bool is_sorted(_It __first, _It __last _VXX_LESS)
{
    return __v1::is_sorted_until(__first, __last _VXX_PASS) == __last;
}
template <class _It, class _It2 _VXX_CMP>
[[nodiscard]] _VXX_CONSTEXPR20 bool
lexicographical_compare(_It __f, _It __l, _It2 __f2, _It2 __l2 _VXX_LESS)
{
    for (; __f2 != __l2; (void)++__f, ++__f2) {
        if (__f == __l || _VXX_LT(*__f, *__f2))
            return true;
        if (_VXX_LT(*__f2, *__f))
            return false;
    }
    return false;
}
template <class _It _VXX_CMP>
_VXX_CONSTEXPR20 bool next_permutation(_It __first, _It __last _VXX_LESS)
{
    if (__first == __last)
        return false;
    _It __i = __last;
    if (__first == --__i)
        return false;
    for (;;) {
        _It __next = __i;
        if (_VXX_LT(*--__i, *__next)) {
            _It __j = __last;
            while (!(_VXX_LT(*__i, *--__j)))
                ;
            __v1::iter_swap(__i, __j);
            __v1::reverse(__next, __last);
            return true;
        }
        if (__i == __first) {
            __v1::reverse(__first, __last);
            return false;
        }
    }
}
template <class _It _VXX_CMP>
_VXX_CONSTEXPR20 bool prev_permutation(_It __first, _It __last _VXX_LESS)
{
    if (__first == __last)
        return false;
    _It __i = __last;
    if (__first == --__i)
        return false;
    for (;;) {
        _It __next = __i;
        if (_VXX_LT(*__next, *--__i)) {
            _It __j = __last;
            while (!(_VXX_LT(*--__j, *__i)))
                ;
            __v1::iter_swap(__i, __j);
            __v1::reverse(__next, __last);
            return true;
        }
        if (__i == __first) {
            __v1::reverse(__first, __last);
            return false;
        }
    }
}

// [alg.merge], [alg.set.operations]
template <class _It, class _It2, class _To _VXX_CMP>
_VXX_CONSTEXPR20 _To merge(_It __f, _It __l, _It2 __f2, _It2 __l2,
                           _To __to _VXX_LESS)
{
    for (; __f != __l && __f2 != __l2; ++__to)
        if (_VXX_LT(*__f2, *__f)) {
            *__to = *__f2;
            ++__f2;
        } else {
            *__to = *__f;
            ++__f;
        }
    return __v1::copy(__f2, __l2, __v1::copy(__f, __l, __to));
}
template <class _It, class _It2 _VXX_CMP>
[[nodiscard]] _VXX_CONSTEXPR20 bool includes(_It __f, _It __l, _It2 __f2,
                                             _It2 __l2 _VXX_LESS)
{
    for (; __f2 != __l2; ++__f) {
        if (__f == __l || _VXX_LT(*__f2, *__f))
            return false;
        if (!(_VXX_LT(*__f, *__f2)))
            ++__f2;
    }
    return true;
}
template <class _It, class _It2, class _To _VXX_CMP>
_VXX_CONSTEXPR20 _To set_union(_It __f, _It __l, _It2 __f2, _It2 __l2,
                               _To __to _VXX_LESS)
{
    for (; __f != __l && __f2 != __l2; ++__to)
        if (_VXX_LT(*__f2, *__f)) {
            *__to = *__f2;
            ++__f2;
        } else {
            *__to = *__f;
            if (!(_VXX_LT(*__f, *__f2)))
                ++__f2;
            ++__f;
        }
    return __v1::copy(__f2, __l2, __v1::copy(__f, __l, __to));
}
template <class _It, class _It2, class _To _VXX_CMP>
_VXX_CONSTEXPR20 _To set_intersection(_It __f, _It __l, _It2 __f2, _It2 __l2,
                                      _To __to _VXX_LESS)
{
    while (__f != __l && __f2 != __l2)
        if (_VXX_LT(*__f, *__f2)) {
            ++__f;
        } else {
            if (!(_VXX_LT(*__f2, *__f))) {
                *__to = *__f;
                ++__to;
                ++__f;
            }
            ++__f2;
        }
    return __to;
}
template <class _It, class _It2, class _To _VXX_CMP>
_VXX_CONSTEXPR20 _To set_difference(_It __f, _It __l, _It2 __f2, _It2 __l2,
                                    _To __to _VXX_LESS)
{
    while (__f != __l && __f2 != __l2)
        if (_VXX_LT(*__f, *__f2)) {
            *__to = *__f;
            ++__to;
            ++__f;
        } else {
            if (!(_VXX_LT(*__f2, *__f)))
                ++__f;
            ++__f2;
        }
    return __v1::copy(__f, __l, __to);
}
template <class _It, class _It2, class _To _VXX_CMP>
_VXX_CONSTEXPR20 _To set_symmetric_difference(_It __f, _It __l, _It2 __f2,
                                              _It2 __l2, _To __to _VXX_LESS)
{
    while (__f != __l && __f2 != __l2)
        if (_VXX_LT(*__f, *__f2)) {
            *__to = *__f;
            ++__to;
            ++__f;
        } else if (_VXX_LT(*__f2, *__f)) {
            *__to = *__f2;
            ++__to;
            ++__f2;
        } else {
            ++__f;
            ++__f2;
        }
    return __v1::copy(__f2, __l2, __v1::copy(__f, __l, __to));
}

// [alg.heap.operations]
template <class _It _VXX_CMP>
[[nodiscard]] _VXX_CONSTEXPR20 _It is_heap_until(_It __first,
                                                 _It __last _VXX_LESS)
{
    const auto __n = __last - __first;
    for (__difference_of<_It> __i = 1; __i < __n; ++__i)
        if (_VXX_LT(__first[(__i - 1) / 2], __first[__i]))
            return __first + __i;
    return __last;
}
template <class _It _VXX_CMP>
[[nodiscard]] _VXX_CONSTEXPR20 bool is_heap(_It __first, _It __last _VXX_LESS)
{
    return __v1::is_heap_until(__first, __last _VXX_PASS) == __last;
}
template <class _It _VXX_CMP>
_VXX_CONSTEXPR20 void push_heap(_It __first, _It __last _VXX_LESS)
{
    auto __hole = __last - __first - 1;
    if (__hole <= 0)
        return;
    __value_of<_It> __v(__v1::move(__first[__hole]));
    while (__hole > 0) {
        const auto __parent = (__hole - 1) / 2;
        if (!(_VXX_LT(__first[__parent], __v)))
            break;
        __first[__hole] = __v1::move(__first[__parent]);
        __hole = __parent;
    }
    __first[__hole] = __v1::move(__v);
}
// the value goes down from `hole` in a heap of n
template <class _It, class _Distance, class _Tp _VXX_CMP>
_VXX_CONSTEXPR20 void __sift_down(_It __first, _Distance __hole, _Distance __n,
                                  _Tp &__v _VXX_LESS)
{
    for (;;) {
        _Distance __child = 2 * __hole + 1;
        if (__child >= __n)
            break;
        if (__child + 1 < __n &&
            _VXX_LT(__first[__child], __first[__child + 1]))
            ++__child;
        if (!(_VXX_LT(__v, __first[__child])))
            break;
        __first[__hole] = __v1::move(__first[__child]);
        __hole = __child;
    }
    __first[__hole] = __v1::move(__v);
}
template <class _It _VXX_CMP>
_VXX_CONSTEXPR20 void pop_heap(_It __first, _It __last _VXX_LESS)
{
    const __difference_of<_It> __n = __last - __first - 1, __top = 0;
    if (__n <= 0)
        return;
    __value_of<_It> __v(__v1::move(__first[__n]));
    __first[__n] = __v1::move(*__first);
    __v1::__sift_down(__first, __top, __n, __v _VXX_PASS);
}
template <class _It _VXX_CMP>
_VXX_CONSTEXPR20 void make_heap(_It __first, _It __last _VXX_LESS)
{
    const __difference_of<_It> __n = __last - __first;
    for (auto __i = __n / 2; __i > 0;) {
        --__i;
        __value_of<_It> __v(__v1::move(__first[__i]));
        __v1::__sift_down(__first, __i, __n, __v _VXX_PASS);
    }
}
template <class _It _VXX_CMP>
_VXX_CONSTEXPR20 void sort_heap(_It __first, _It __last _VXX_LESS)
{
    for (; __last - __first > 1; --__last)
        __v1::pop_heap(__first, __last _VXX_PASS);
}

// [sort]
template <class _It _VXX_CMP>
_VXX_CONSTEXPR20 void __insertion_sort(_It __first, _It __last _VXX_LESS)
{
    if (__first == __last)
        return;
    for (_It __i = __first + 1; __i != __last; ++__i) {
        _It __at = __i;
        if (!(_VXX_LT(*__i, __at[-1])))
            continue;
        __value_of<_It> __v(__v1::move(*__i));
        do {
            *__at = __v1::move(__at[-1]);
            --__at;
        } while (__at != __first && _VXX_LT(__v, __at[-1]));
        *__at = __v1::move(__v);
    }
}
// the median of three goes to the front
template <class _It _VXX_CMP>
_VXX_CONSTEXPR20 void __choose_pivot(_It __first, _It __last _VXX_LESS)
{
    _It __mid = __first + (__last - __first) / 2, __end = __last - 1;
    if (_VXX_LT(*__mid, *__first)) {
        if (_VXX_LT(*__first, *__end))
            return;
        __v1::iter_swap(__first, _VXX_LT(*__mid, *__end) ? __end : __mid);
    } else if (_VXX_LT(*__first, *__end)) {
        __v1::iter_swap(__first, _VXX_LT(*__mid, *__end) ? __mid : __end);
    }
}
// Around the pivot in front: what is less goes before it; returns its place
template <class _It _VXX_CMP>
_VXX_CONSTEXPR20 _It __divide(_It __first, _It __last _VXX_LESS)
{
    __value_of<_It> __pivot(__v1::move(*__first));
    _It __store = __first;
    if constexpr (__is_scalar(__value_of<_It>)) {
        // (no branch on the comparison, which a processor can't foresee)
        for (_It __i = __first + 1; __i != __last; ++__i) {
            const auto __v = *__i;
            const bool __before = _VXX_LT(__v, __pivot);
            *__i = __store[1];
            __store[1] = __v;
            __store += __before;
        }
        *__first = *__store;
    } else {
        _It __i = __first, __j = __last;
        for (;;) {
            while (++__i != __last && _VXX_LT(*__i, __pivot))
                ;
            while (__i < --__j && !(_VXX_LT(*__j, __pivot)))
                ;
            if (!(__i < __j))
                break;
            __v1::iter_swap(__i, __j);
        }
        __store = __i - 1;
        if (__store != __first)
            *__first = __v1::move(*__store);
    }
    *__store = __v1::move(__pivot);
    return __store;
}
template <class _It _VXX_CMP>
_VXX_CONSTEXPR20 void __sort_within(_It __first, _It __last, int __depth,
                                    bool __leftmost _VXX_LESS)
{
    while (__last - __first > 24) {
        if (!__depth--) {
            __v1::make_heap(__first, __last _VXX_PASS);
            __v1::sort_heap(__first, __last _VXX_PASS);
            return;
        }
        __v1::__choose_pivot(__first, __last _VXX_PASS);
        // nothing here is less than what stands before the range: where the pivot is its equal, so are all that are not
        // greater, and they are in place
        if (!__leftmost && !(_VXX_LT(__first[-1], *__first))) {
            _It __to = __first;
            for (_It __i = __first + 1; __i != __last; ++__i)
                if (!(_VXX_LT(*__first, *__i)))
                    if (++__to != __i)
                        __v1::iter_swap(__to, __i);
            __first = ++__to;
            continue;
        }
        _It __mid = __v1::__divide(__first, __last _VXX_PASS);
        __v1::__sort_within(__first, __mid, __depth, __leftmost _VXX_PASS);
        __first = __mid + 1;
        __leftmost = false;
    }
    __v1::__insertion_sort(__first, __last _VXX_PASS);
}
template <class _It _VXX_CMP>
_VXX_CONSTEXPR20 void sort(_It __first, _It __last _VXX_LESS)
{
#ifdef _VXX_IS_LESS
    if constexpr (__sorted_in_library<_It>)
        if (!__builtin_is_constant_evaluated()) {
            __v1::__sort(__first, __last);
            return;
        }
#endif
    const auto __n = static_cast<unsigned long long>(__last - __first);
    if (__n > 1)
        __v1::__sort_within(__first, __last, 2 * (64 - __builtin_clzll(__n)),
                            true _VXX_PASS);
}

// [stable.sort].  Runs of 12 are sorted in place, then merged between the range and the buffer
template <class _From, class _To _VXX_CMP>
_VXX_CONSTEXPR20 void __merge_runs(_From __first, size_t __n, _To __to,
                                   size_t __run _VXX_LESS)
{
    for (size_t __at = 0; __at < __n; __at += 2 * __run) {
        size_t __i = __at;
        const size_t __mid = __n - __at < __run ? __n : __at + __run;
        size_t __j = __mid;
        const size_t __end = __n - __mid < __run ? __n : __mid + __run;
        for (; __i != __mid && __j != __end; ++__to)
            if (_VXX_LT(__first[__j], __first[__i]))
                *__to = __v1::move(__first[__j++]);
            else
                *__to = __v1::move(__first[__i++]);
        for (; __i != __mid; ++__to)
            *__to = __v1::move(__first[__i++]);
        for (; __j != __end; ++__to)
            *__to = __v1::move(__first[__j++]);
    }
}
template <class _It _VXX_CMP>
_VXX_CONSTEXPR20 void stable_sort(_It __first, _It __last _VXX_LESS)
{
    using _Tp = __value_of<_It>;
    const size_t __n = static_cast<size_t>(__last - __first);
    constexpr size_t __short = 12;
    for (size_t __at = 0; __at < __n; __at += __short)
        __v1::__insertion_sort(
            __first + static_cast<__difference_of<_It>>(__at),
            __first + static_cast<__difference_of<_It>>(
                          __n - __at < __short ? __n : __at + __short)
                          _VXX_PASS);
    if (__n <= __short)
        return;
    __buffer<_Tp> __b(__n);
    _Tp *const __to = __b.__take(__first, __n);
    bool __in_buffer = true;
    for (size_t __run = __short; __run < __n;
         __run *= 2, __in_buffer = !__in_buffer)
        if (__in_buffer)
            __v1::__merge_runs(__to, __n, __first, __run _VXX_PASS);
        else
            __v1::__merge_runs(__first, __n, __to, __run _VXX_PASS);
    if (__in_buffer)
        __v1::move(__to, __to + __n, __first);
}
template <class _It _VXX_CMP>
_VXX_CONSTEXPR20 void inplace_merge(_It __first, _It __mid,
                                    _It __last _VXX_LESS)
{
    if (__first == __mid || __mid == __last)
        return;
    const size_t __n = static_cast<size_t>(__v1::distance(__first, __mid));
    __buffer<__value_of<_It>> __b(__n);
    auto *__i = __b.__take(__first, __n), *__end = __i + __n;
    for (; __i != __end && __mid != __last; ++__first)
        if (_VXX_LT(*__mid, *__i)) {
            *__first = __v1::move(*__mid);
            ++__mid;
        } else {
            *__first = __v1::move(*__i++);
        }
    __v1::move(__i, __end, __first);
}
template <class _It _VXX_CMP>
_VXX_CONSTEXPR20 void partial_sort(_It __first, _It __mid, _It __last _VXX_LESS)
{
    const __difference_of<_It> __n = __mid - __first, __top = 0;
    if (!__n)
        return;
    __v1::make_heap(__first, __mid _VXX_PASS);
    for (_It __i = __mid; __i != __last; ++__i)
        if (_VXX_LT(*__i, *__first)) {
            __value_of<_It> __v(__v1::move(*__i));
            *__i = __v1::move(*__first);
            __v1::__sift_down(__first, __top, __n, __v _VXX_PASS);
        }
    __v1::sort_heap(__first, __mid _VXX_PASS);
}
template <class _It, class _To _VXX_CMP>
_VXX_CONSTEXPR20 _To partial_sort_copy(_It __f, _It __l, _To __first,
                                       _To __last _VXX_LESS)
{
    _To __end = __first;
    for (; __f != __l && __end != __last; (void)++__f, ++__end)
        *__end = *__f;
    const __difference_of<_To> __n = __end - __first, __top = 0;
    if (!__n)
        return __end;
    __v1::make_heap(__first, __end _VXX_PASS);
    for (; __f != __l; ++__f)
        if (_VXX_LT(*__f, *__first)) {
            __value_of<_To> __v(*__f);
            __v1::__sift_down(__first, __top, __n, __v _VXX_PASS);
        }
    __v1::sort_heap(__first, __end _VXX_PASS);
    return __end;
}
template <class _It _VXX_CMP>
_VXX_CONSTEXPR20 void nth_element(_It __first, _It __nth, _It __last _VXX_LESS)
{
    if (__nth == __last)
        return;
    int __depth = 2 * (64 - __builtin_clzll(static_cast<unsigned long long>(
                                __last - __first)));
    bool __leftmost = true;
    while (__last - __first > 24) {
        if (!__depth--) {
            __v1::partial_sort(__first, __nth + 1, __last _VXX_PASS);
            return;
        }
        __v1::__choose_pivot(__first, __last _VXX_PASS);
        if (!__leftmost && !(_VXX_LT(__first[-1], *__first))) {
            _It __to = __first;
            for (_It __i = __first + 1; __i != __last; ++__i)
                if (!(_VXX_LT(*__first, *__i)))
                    if (++__to != __i)
                        __v1::iter_swap(__to, __i);
            if (__nth <= __to)
                return;
            __first = ++__to;
            continue;
        }
        _It __mid = __v1::__divide(__first, __last _VXX_PASS);
        if (__mid == __nth)
            return;
        if (__nth < __mid) {
            __last = __mid;
        } else {
            __first = __mid + 1;
            __leftmost = false;
        }
    }
    __v1::__insertion_sort(__first, __last _VXX_PASS);
}

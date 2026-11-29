/* [expr.const]/5.16 with [ext:clang_atomic]: a constructor's mem-initializer
   of an _Atomic(T) member (std::atomic's storage) is the assignment of a T
   to a scalar, so `constinit static std::atomic<int> x = 0;` (libc++'s
   ios_base::xalloc) is constant initialization */
template <class T>
struct storage {
    storage() = default;
    constexpr explicit storage(T value) : cell(value) {}
    _Atomic(T) cell;
};

template <class T>
struct counter : storage<T> {
    counter() = default;
    constexpr counter(T value) : storage<T>(value) {}
    T next() { return __c11_atomic_fetch_add(&this->cell, 1, __ATOMIC_SEQ_CST); }
};

int allocate()
{
    constinit static counter<int> index = 5;
    return index.next();
}

int main()
{
    if (allocate() != 5)
        return 1;
    if (allocate() != 6)
        return 2;
    return 0;
}

/* cxx-run-vflags: -fvir-cxx=only */
/* [ext:clang_atomic] _Atomic(double) through the __c11 builtins, as
   libc++'s std::atomic<double> (Highway's spin_test): init, store, load,
   exchange, compare-exchange, assignment and compound assignment */
template <class T> struct atomic_base {
    _Atomic(T) value;
};
template <class T> T load(const volatile atomic_base<T> *a)
{
    using pointer = __remove_const(decltype(a->value)) *;
    return __c11_atomic_load(const_cast<pointer>(&a->value), 5);
}
int main()
{
    atomic_base<double> a;
    __c11_atomic_init(&a.value, 1.5);
    __c11_atomic_store(&a.value, 2.5, 5);
    if (load(&a) != 2.5)
        return 1;
    if (__c11_atomic_exchange(&a.value, 4.0, 5) != 2.5)
        return 2;
    double expected = 4.0;
    if (!__c11_atomic_compare_exchange_strong(&a.value, &expected, 8.0, 5, 5))
        return 3;
    a.value += 1.0;
    if (load(&a) != 9.0)
        return 4;
    a.value -= 1.0;
    a.value *= 4.0;
    a.value /= 2.0;
    if (load(&a) != 16.0)
        return 6;
    _Atomic(int) i = 7;
    i *= 6;
    i <<= 2;
    i %= 100;
    i += 2.5;
    if (i != 70)
        return 7;
    _Atomic(float) f = 0.5f;
    f = 1.5f;
    return f == 1.5f ? 0 : 5;
}

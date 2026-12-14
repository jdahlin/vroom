// [ext:clang_atomic] __atomic_fetch_min and _max (the value before),
// __atomic_min_fetch and _max_fetch (the value stored), __c11_atomic_fetch_min
// and _max, signed or unsigned by the object's type.
int main()
{
    int i = 5;
    if (__atomic_fetch_min(&i, -2, __ATOMIC_SEQ_CST) != 5 || i != -2)
        return 1;
    if (__atomic_fetch_max(&i, 9, __ATOMIC_SEQ_CST) != -2 || i != 9)
        return 2;
    if (__atomic_min_fetch(&i, 3, __ATOMIC_SEQ_CST) != 3 || i != 3)
        return 3;
    if (__atomic_max_fetch(&i, 1, __ATOMIC_SEQ_CST) != 3 || i != 3)
        return 4;
    unsigned u = 7;
    if (__atomic_fetch_max(&u, 0xfffffff0u, __ATOMIC_ACQUIRE) != 7 ||
        u != 0xfffffff0u)
        return 5;
    if (__atomic_min_fetch(&u, 4u, __ATOMIC_RELEASE) != 4u || u != 4u)
        return 6;
    long long l = -(1LL << 40);
    if (__atomic_fetch_max(&l, 3LL, __ATOMIC_SEQ_CST) != -(1LL << 40) ||
        l != 3)
        return 7;
    unsigned long long ul = 1ULL << 63;
    if (__atomic_fetch_min(&ul, 10ULL, __ATOMIC_SEQ_CST) != (1ULL << 63) ||
        ul != 10)
        return 8;
    return 0;
}

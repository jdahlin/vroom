/* cxx-run-flags: -std=c++20 -fno-sema2 */
// [ext:gnu_library_builtins] the atomics that move an object of 16 bytes, or one
// less aligned than its size, are libatomic's functions; the ones here stand
// for them, since the tests link without that library.
using size_t = decltype(sizeof 0);
using pair = unsigned __int128;
extern "C" {
void load(size_t n, const void *p, void *to, int) __asm__("__atomic_load");
void store(size_t n, void *p, const void *from, int) __asm__("__atomic_store");
void swap(size_t n, void *p, const void *from, void *to,
          int) __asm__("__atomic_exchange");
bool swap_if(size_t n, void *p, void *expected, const void *desired, int,
             int) __asm__("__atomic_compare_exchange");
void load(size_t n, const void *p, void *to, int)
{
    __builtin_memcpy(to, p, n);
}
void store(size_t n, void *p, const void *from, int)
{
    __builtin_memcpy(p, from, n);
}
void swap(size_t n, void *p, const void *from, void *to, int)
{
    __builtin_memcpy(to, p, n);
    __builtin_memcpy(p, from, n);
}
bool swap_if(size_t n, void *p, void *expected, const void *desired, int, int)
{
    if (__builtin_memcmp(p, expected, n)) {
        __builtin_memcpy(expected, p, n);
        return false;
    }
    __builtin_memcpy(p, desired, n);
    return true;
}
}

struct Two {
    long long first, second;
};
struct Bytes {
    char c[4];
};
static const pair big = (pair)7 << 64 | 9;

int main()
{
    _Atomic(pair) a;
    __c11_atomic_init(&a, 1);
    if (__c11_atomic_load(&a, __ATOMIC_SEQ_CST) != 1)
        return 1;
    __c11_atomic_store(&a, big, __ATOMIC_SEQ_CST);
    pair expected = 3;
    if (__c11_atomic_compare_exchange_weak(&a, &expected, 4, __ATOMIC_SEQ_CST,
                                           __ATOMIC_SEQ_CST) ||
        expected != big)
        return 2;
    if (!__c11_atomic_compare_exchange_strong(
            &a, &expected, 4, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST))
        return 3;
    if (__c11_atomic_exchange(&a, big, __ATOMIC_SEQ_CST) != 4)
        return 4;

    pair p = big;
    __atomic_store_n(&p, __atomic_load_n(&p, __ATOMIC_RELAXED) + 1,
                     __ATOMIC_SEQ_CST);
    if (__atomic_exchange_n(&p, 5, __ATOMIC_SEQ_CST) != big + 1)
        return 5;
    expected = 5;
    if (!__atomic_compare_exchange_n(&p, &expected, big, true, __ATOMIC_SEQ_CST,
                                     __ATOMIC_SEQ_CST) ||
        p != big)
        return 6;

    Two t{1, 2}, u{3, 4}, old{};
    __atomic_exchange(&t, &u, &old, __ATOMIC_SEQ_CST);
    if (old.second != 2 || t.first != 3)
        return 7;
    __atomic_load(&t, &old, __ATOMIC_SEQ_CST);
    u.second = 6;
    if (!__atomic_compare_exchange(&t, &old, &u, false, __ATOMIC_SEQ_CST,
                                   __ATOMIC_SEQ_CST) ||
        t.second != 6)
        return 8;
    old.first = 8;
    __atomic_store(&t, &old, __ATOMIC_SEQ_CST);
    if (t.first != 8)
        return 9;

    Bytes b{{1, 2, 3, 4}}, c{};
    __atomic_load(&b, &c, __ATOMIC_SEQ_CST);
    if (c.c[3] != 4)
        return 10;

    _Atomic(Two) held;
    __c11_atomic_init(&held, t);
    __c11_atomic_store(&held, Two{9, 10}, __ATOMIC_SEQ_CST);
    return __c11_atomic_load(&held, __ATOMIC_SEQ_CST).second != 10;
}

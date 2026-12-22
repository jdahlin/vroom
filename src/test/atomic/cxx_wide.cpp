/* [ext:clang_atomic] sema2's _Atomic objects of the sizes libatomic serves
   (3, 17 and 24 bytes, __int128, long double) and increments of narrow and
   wide ones by two threads.  Returns the number of the check that fails. */
/* (declared here: -fsema2 does not analyse <pthread.h>'s unnamed bit-fields
   yet) */
extern "C" int pthread_create(unsigned long *thread, const void *attributes,
                              void *(*start)(void *), void *argument);
extern "C" int pthread_join(unsigned long thread, void **result);

struct Three {
    char c[3];
};
struct Seventeen {
    char c[17];
};
struct Triple {
    long a, b, c;
};

_Atomic(Three) three = Three{{1, 2, 3}};
_Atomic(Seventeen) seventeen = Seventeen{{9}};
_Atomic(__int128) wide = 5;
_Atomic(long double) extended = 2;
_Atomic(int) shared;
_Atomic(unsigned char) narrow;
_Atomic(__int128) wide_shared;
_Atomic(double) floating;

static void *increment(void *)
{
    for (int i = 0; i < 10000; i++) {
        shared++;
        narrow += 1;
        wide_shared += 1;
        floating += 1;
    }
    return nullptr;
}

static int sizes()
{
    Three t = __c11_atomic_load(&three, 5);
    Three expected = {{1, 2, 3}};
    if (t.c[2] != 3 || sizeof(three) != 4 ||
        !__c11_atomic_compare_exchange_strong(&three, &expected,
                                              Three{{4, 5, 6}}, 5, 5) ||
        __c11_atomic_load(&three, 5).c[0] != 4)
        return 1;
    Seventeen s = __c11_atomic_exchange(&seventeen, Seventeen{{7}}, 5);
    if (s.c[0] != 9 || __c11_atomic_load(&seventeen, 5).c[0] != 7)
        return 2;
    Triple big = {1, 2, 3}, out, in = {4, 5, 6};
    __atomic_exchange(&big, &in, &out, 5);
    if (out.c != 3 || big.a != 4 ||
        __atomic_compare_exchange(&big, &out, &in, false, 5, 5) || out.b != 5)
        return 3;
    wide++;
    wide += 7;
    wide <<= 100;
    if ((__int128)wide >> 100 != 13)
        return 4;
    __int128 w = 1;
    __atomic_fetch_add(&w, (__int128)1 << 80, 5);
    if (__atomic_sub_fetch(&w, 2, 5) != ((__int128)1 << 80) - 1 ||
        __sync_add_and_fetch(&w, 1) != (__int128)1 << 80)
        return 5;
    extended++;
    extended *= 2;
    /* (no compare-exchange: what the padding of a long double holds is no
       part of its value) */
    if (__c11_atomic_exchange(&extended, 1.25L, 5) != 6 || extended != 1.25L)
        return 6;
    return 0;
}

/* 16 bytes aligned to them, which libatomic's functions of that size take:
   __float128's arithmetic (where the target has the type), which they have
   none of, and a struct */
struct alignas(16) Two {
    long a, b;
};

static int sixteen()
{
#ifdef __SIZEOF_FLOAT128__
    _Atomic(__float128) q = 1.5;
    if (__c11_atomic_fetch_add(&q, (__float128)2, 5) != 1.5 || q != 3.5)
        return 1;
    __float128 plain = 2;
    if (__atomic_add_fetch(&plain, (__float128)3, 5) != 5 ||
        __atomic_fetch_sub(&plain, (__float128)1, 5) != 5 || plain != 4 ||
        __atomic_fetch_min(&plain, (__float128)1, 5) != 4 || plain != 1 ||
        __atomic_fetch_max(&plain, (__float128)7, 5) != 1 || plain != 7)
        return 2;
#endif
    Two two = {1, 2}, out, next = {3, 4};
    __atomic_exchange(&two, &next, &out, 5);
    if (out.b != 2 || two.a != 3 ||
        __atomic_compare_exchange(&two, &out, &next, false, 5, 5) ||
        out.a != 3 || !__atomic_compare_exchange(&two, &out, &next, false, 5, 5))
        return 3;
    __atomic_store(&two, &out, 5);
    __atomic_load(&two, &next, 5);
    __int128 n = 6;
    if (next.b != 4 || __sync_val_compare_and_swap(&n, 6, 8) != 6 ||
        !__sync_bool_compare_and_swap(&n, 8, 9) ||
        __sync_lock_test_and_set(&n, 10) != 9 ||
        __sync_fetch_and_nand(&n, 3) != 10 || n != ~(__int128)2 ||
        __atomic_exchange_n(&n, 1, 5) != ~(__int128)2 || n != 1)
        return 4;
    return 0;
}

int main()
{
    if (int failed = sixteen())
        return 10 + failed;
    if (int failed = sizes())
        return failed;
    unsigned long first, other;
    if (pthread_create(&first, nullptr, increment, nullptr) ||
        pthread_create(&other, nullptr, increment, nullptr))
        return 7;
    pthread_join(first, nullptr);
    pthread_join(other, nullptr);
    if (shared != 20000 || narrow != 20000 % 256 || wide_shared != 20000 ||
        floating != 20000)
        return 8;
    return 0;
}

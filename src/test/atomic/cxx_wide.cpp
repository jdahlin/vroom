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

int main()
{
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

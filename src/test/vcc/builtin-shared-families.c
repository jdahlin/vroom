/* The builtins C and C++ lower separately (doc/PLAN-builtins.md): one source for both, so the
   two front ends must agree.  cxx/run/builtin-shared-families.cpp includes this file.  Exits
   with the line of the first failed check. */
#define CHECK(x)                                                             \
    do {                                                                     \
        if (!(x))                                                            \
            return __LINE__ % 256;                                           \
    } while (0)

static int atomics(void)
{
    int v = 10, expected = 0, desired = 7;
    CHECK(__atomic_load_n(&v, __ATOMIC_ACQUIRE) == 10);
    __atomic_store_n(&v, 12, __ATOMIC_RELEASE);
    CHECK(__atomic_exchange_n(&v, 5, __ATOMIC_SEQ_CST) == 12);
    CHECK(__atomic_fetch_add(&v, 3, __ATOMIC_RELAXED) == 5);
    CHECK(__atomic_add_fetch(&v, 2, __ATOMIC_RELAXED) == 10);
    CHECK(__atomic_fetch_sub(&v, 1, __ATOMIC_SEQ_CST) == 10);
    CHECK(__atomic_fetch_and(&v, 12, __ATOMIC_SEQ_CST) == 9);
    CHECK(__atomic_or_fetch(&v, 3, __ATOMIC_SEQ_CST) == 11);
    CHECK(__atomic_xor_fetch(&v, 1, __ATOMIC_SEQ_CST) == 10);
    CHECK(__atomic_nand_fetch(&v, 6, __ATOMIC_SEQ_CST) == ~2);
    CHECK(!__atomic_compare_exchange_n(&v, &expected, 1, 0, __ATOMIC_SEQ_CST,
                                       __ATOMIC_SEQ_CST));
    CHECK(expected == ~2);
    CHECK(__atomic_compare_exchange(&v, &expected, &desired, 0, __ATOMIC_SEQ_CST,
                                    __ATOMIC_SEQ_CST));
    CHECK(v == 7);
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
    __atomic_signal_fence(__ATOMIC_SEQ_CST);
    CHECK(__sync_fetch_and_add(&v, 1) == 7);
    CHECK(__sync_val_compare_and_swap(&v, 8, 9) == 8);
    CHECK(__sync_bool_compare_and_swap(&v, 9, 4));
    CHECK(__sync_lock_test_and_set(&v, 1) == 4);
    __sync_lock_release(&v);
    __sync_synchronize();
    CHECK(v == 0);
    /* the sized forms, the __sync extrema and swap */
    CHECK(__sync_add_and_fetch_4(&v, 12) == 12);
    CHECK(__sync_sub_and_fetch(&v, 2) == 10);
    CHECK(__sync_and_and_fetch(&v, 6) == 2);
    CHECK(__sync_fetch_and_or(&v, 5) == 2);
    CHECK(__sync_xor_and_fetch(&v, 2) == 5);
    CHECK(__sync_fetch_and_nand(&v, 3) == 5 && v == ~1);
    CHECK(__sync_fetch_and_max(&v, 9) == ~1 && v == 9);
    CHECK(__sync_fetch_and_min(&v, -3) == 9 && v == -3);
    unsigned u = 4294967293u;
    CHECK(__sync_fetch_and_umax(&u, 7u) == 4294967293u && u == 4294967293u);
    CHECK(__sync_fetch_and_umin(&u, 7u) == 4294967293u && u == 7u);
    v = 7;
    CHECK(__sync_swap(&v, 1) == 7 && v == 1);
    return 0;
}

static int arithmetic(volatile int big, volatile unsigned one)
{
    int s;
    unsigned u, carry;
    long long wide;
    CHECK(__builtin_add_overflow(big, 1, &s) && s == -2147483647 - 1);
    CHECK(!__builtin_add_overflow(big, 1, &wide) && wide == 2147483648LL);
    CHECK(__builtin_sub_overflow(0u, one, &u) && u == 4294967295u);
    CHECK(__builtin_mul_overflow(big, 2, &s) && s == -2);
    CHECK(__builtin_addc(4294967295u, one, 1u, &carry) == 1u && carry == 1u);
    CHECK(__builtin_clz(one) == 31 && __builtin_ctz(one << 4) == 4);
    CHECK(__builtin_popcount(big) == 31 && __builtin_parity(big) == 1);
    CHECK(__builtin_ffs(0) == 0 && __builtin_ffsll(one << 3) == 4);
    CHECK(__builtin_clrsb(one) == 30);
    CHECK(__builtin_bswap16(one) == 256 && __builtin_bswap32(one) == 1u << 24);
    CHECK(__builtin_bswap64(one) == 1ull << 56);
    CHECK(__builtin_rotateleft32(one, 33) == 2u);
    CHECK(__builtin_abs(-big) == big);
    return 0;
}

static int floating(volatile double zero)
{
    double inf = 1.0 / zero, nan = zero / zero;
    CHECK(__builtin_isinf(inf) && !__builtin_isinf(zero));
    CHECK(__builtin_isnan(nan) && !__builtin_isnan(inf));
    CHECK(__builtin_isfinite(zero) && !__builtin_isfinite(nan));
    CHECK(__builtin_signbit(-zero) && !__builtin_signbit(zero));
    CHECK(__builtin_isunordered(nan, zero) && __builtin_isless(zero, inf));
    CHECK(__builtin_fpclassify(1, 2, 3, 4, 5, zero) == 5);
    CHECK(__builtin_copysign(2.0, -zero) == -2.0);
    return 0;
}

int main(void)
{
    int failed = atomics();
    if (failed)
        return failed;
    __builtin_prefetch(&failed, 1, 1);
    failed = arithmetic(2147483647, 1);
    if (failed)
        return failed;
    return floating(0.0);
}

// std: c++20
/* cxx-run-flags: -fsema2 */
/* [ext:clang_atomic] the values of _Atomic objects and the atomic builtins of
   objects of at most 8 bytes, which need no libatomic (src/test/atomic has
   the wide and odd sizes).  Returns the number of the check that fails. */
typedef _Atomic(int) AI;
struct Pair {
    int a, b;
};
typedef _Atomic(Pair) AP;
enum colour { red, green, blue };
struct Holder {
    AI n;
    _Atomic(double) d = 2.5;
    AI several[3];
    Holder() : n(7), several{1, 2} {}
};

int arr[4] = {10, 20, 30, 40};
int plain = 7;
_Atomic(int *) second = arr + 1;
_Atomic(const char *) text = "xy";
AI counted = 5;
AP pair = Pair{1, 2};

static int read_pair(AP &p, int which)
{
    Pair read = __c11_atomic_load(&p, __ATOMIC_SEQ_CST);
    if (which)
        return read.b;
    return read.a;
}

static AP made(int a, int b)
{
    return Pair{a, b};
}

static int by_value(AP p)
{
    return read_pair(p, 0) * 10 + read_pair(p, 1);
}

static int taken(AI v)
{
    return v + 1;
}

static int values()
{
    Holder h;
    if (h.n != 7 || h.d != 2.5 || h.several[0] != 1 || h.several[2] != 0)
        return 1;
    AI a = 3;
    if (a++ != 3 || ++a != 5 || a-- != 5 || --a != 3)
        return 2;
    a += 7;
    a -= 1;
    a *= 5;
    a /= 3;
    a %= 7;
    a <<= 4;
    a >>= 1;
    a |= 1;
    a ^= 6;
    a &= 13;
    if (a != 13)
        return 3;
    _Atomic(bool) b = false;
    b = true;
    b |= false;
    if (!b)
        return 4;
    _Atomic(colour) c = green;
    c = blue;
    if (c != blue)
        return 5;
    _Atomic(float) f = 1.5f;
    f += 2;
    ++f;
    f *= 2;
    if (f != 9.0f)
        return 6;
    _Atomic(unsigned char) narrow = 250;
    if ((narrow += 10) != 4 || ++narrow != 5)
        return 7;
    _Atomic(short) edge = 32767;
    if (++edge != -32768)
        return 8;
    second++;
    ++second;
    second--;
    if (*second != 30 || second - arr != 2)
        return 9;
    if (*text != 'x')
        return 10;
    text++;
    if (*text != 'y')
        return 11;
    volatile AI v = 1;
    v++;
    v += 3;
    if (v != 5)
        return 12;
    if (counted != 5 || taken(counted) != 6 || (counted ? counted : a) != 5)
        return 13;
    static AI kept = 4;
    thread_local _Atomic(long) own = 5;
    kept += 1;
    own++;
    if (kept != 5 || own != 6)
        return 14;
    return 0;
}

static int classes()
{
    if (by_value(made(3, 4)) != 34)
        return 20;
    pair = Pair{5, 6};
    AP copy = made(7, 8);
    pair = pair;
    if (read_pair(pair, 0) != 5 || read_pair(copy, 1) != 8)
        return 21;
    Pair expected = {0, 0}, next = {9, 9};
    if (__c11_atomic_compare_exchange_strong(&pair, &expected, next, 5, 5) ||
        expected.b != 6)
        return 22;
    if (!__c11_atomic_compare_exchange_strong(&pair, &expected, next, 5, 5) ||
        __c11_atomic_exchange(&pair, Pair{1, 1}, 5).a != 9)
        return 23;
    return 0;
}

static int c11_builtins()
{
    AI a;
    __c11_atomic_init(&a, 3);
    int expected = 1;
    if (__c11_atomic_exchange(&a, 9, 0) != 3 ||
        __c11_atomic_compare_exchange_strong(&a, &expected, 2, 5, 5) ||
        expected != 9)
        return 30;
    if (__c11_atomic_fetch_add(&a, 1, 5) != 9 ||
        __c11_atomic_fetch_sub(&a, 2, 5) != 10 ||
        __c11_atomic_fetch_and(&a, 12, 5) != 8 ||
        __c11_atomic_fetch_or(&a, 3, 5) != 8 ||
        __c11_atomic_fetch_xor(&a, 5, 5) != 11 ||
        __c11_atomic_fetch_nand(&a, 6, 5) != 14 ||
        __c11_atomic_fetch_max(&a, 100, 5) != -7 ||
        __c11_atomic_fetch_min(&a, -9, 5) != 100 || a != -9)
        return 31;
    _Atomic(int *) p = arr;
    if (__c11_atomic_fetch_add(&p, 3, 5) != arr ||
        __c11_atomic_fetch_sub(&p, 1, 5) != arr + 3 ||
        __c11_atomic_load(&p, 2) != arr + 2)
        return 32;
    _Atomic(double) d = 1.5;
    __c11_atomic_fetch_add(&d, 2.25, 5);
    __c11_atomic_fetch_min(&d, -1.0, 5);
    if (d != -1.0)
        return 33;
    return 0;
}

static int gnu_builtins()
{
    int a = 3, out = 0, in = 8;
    __atomic_load(&a, &out, 5);
    __atomic_store(&a, &in, 5);
    __atomic_exchange(&a, &out, &in, 5);
    if (a != 3 || in != 8 || __atomic_exchange_n(&a, 11, 5) != 3)
        return 40;
    int expected = 11;
    if (!__atomic_compare_exchange_n(&a, &expected, 12, false, 5, 5) ||
        __atomic_compare_exchange(&a, &expected, &out, true, 5, 5) ||
        expected != 12)
        return 41;
    if (__atomic_add_fetch(&a, 2, 5) != 14 || __atomic_fetch_sub(&a, 1, 5) != 14 ||
        __atomic_nand_fetch(&a, 5, 5) != -6 ||
        __atomic_max_fetch(&a, 60, 5) != 60 ||
        __atomic_fetch_min(&a, 2, 5) != 60 || a != 2)
        return 42;
    /* (bytes, not elements) */
    int *p = arr;
    __atomic_fetch_add(&p, sizeof(int), 5);
    if (p != arr + 1)
        return 43;
    unsigned char c = 250;
    unsigned short s = 1;
    if (__atomic_add_fetch(&c, 10, 5) != 4 ||
        __atomic_sub_fetch(&s, 2, 5) != 65535)
        return 44;
    float f = 1;
    if (__atomic_add_fetch(&f, 2.5f, 5) != 3.5f)
        return 45;
    bool flag = false;
    if (__atomic_test_and_set(&flag, 5) || !__atomic_test_and_set(&flag, 5))
        return 46;
    __atomic_clear(&flag, 5);
    __atomic_thread_fence(5);
    __atomic_signal_fence(5);
    __c11_atomic_thread_fence(5);
    __c11_atomic_signal_fence(5);
    __sync_synchronize();
    if (flag)
        return 47;
    int n = 3;
    if (__sync_fetch_and_add(&n, 2) != 3 || __sync_sub_and_fetch(&n, 1) != 4 ||
        __sync_val_compare_and_swap(&n, 4, 9) != 4 ||
        !__sync_bool_compare_and_swap(&n, 9, 5) ||
        __sync_lock_test_and_set(&n, 6) != 5 || __sync_swap(&n, 7) != 6)
        return 48;
    __sync_lock_release(&n);
    if (n)
        return 49;
    if (!__atomic_always_lock_free(sizeof(long long), 0) ||
        !__atomic_is_lock_free(4, &plain) || !__c11_atomic_is_lock_free(8))
        return 50;
    return 0;
}

static_assert(sizeof(AI) == 4 && sizeof(AP) == 8 && alignof(AP) == 8);
constexpr AI constant = 4;
static_assert(constant == 4);

int main()
{
    if (int failed = values())
        return failed;
    if (int failed = classes())
        return failed;
    if (int failed = c11_builtins())
        return failed;
    return gnu_builtins();
}

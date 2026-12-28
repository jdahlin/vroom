/* [impl.clang] GNU's atomic builtins of integers, pointers, enumerations
   and trivially copyable classes, and the va_list ones */
extern "C" int printf(const char *, ...);
/* (unsigned long has 32 bits on Windows) */
using Word = __UINTPTR_TYPE__;

enum Order { Relaxed, Strong = 5 };

struct Pair {
    long long a : 32, b : 32;
};
Pair pair = {1, 2};

template <class T> void integer(T start, T operand)
{
    T x = start;
    long long total = 0;
    total += __atomic_fetch_add(&x, operand, __ATOMIC_SEQ_CST);
    total = total * 3 + __atomic_add_fetch(&x, operand, __ATOMIC_RELAXED);
    total = total * 3 + __atomic_fetch_sub(&x, (T)1, __ATOMIC_ACQ_REL);
    total = total * 3 + __atomic_sub_fetch(&x, (T)2, __ATOMIC_ACQ_REL);
    total = total * 3 + __atomic_fetch_and(&x, (T)0x7e, __ATOMIC_ACQ_REL);
    total = total * 3 + __atomic_or_fetch(&x, (T)0x11, __ATOMIC_ACQ_REL);
    total = total * 3 + __atomic_fetch_xor(&x, operand, __ATOMIC_ACQ_REL);
    total = total * 3 + __atomic_nand_fetch(&x, (T)0x3c, __ATOMIC_ACQ_REL);
    total = total * 3 + __atomic_fetch_min(&x, (T)5, __ATOMIC_ACQ_REL);
    total = total * 3 + __atomic_max_fetch(&x, (T)9, __ATOMIC_ACQ_REL);
    printf("%lld %lld\n", total, (long long)x);
    T old = __atomic_exchange_n(&x, operand, __ATOMIC_SEQ_CST);
    T expected = start;
    bool first = __atomic_compare_exchange_n(&x, &expected, old, false, 5, 5);
    bool second = __atomic_compare_exchange_n(&x, &expected, old, true, 5, 0);
    printf("%d %d %d %d", first, second, (int)expected,
           (int)__atomic_load_n(&x, Strong));
    __atomic_store_n(&x, (T)-3, __ATOMIC_RELEASE);
    printf(" %d\n", (int)x);
    T y = __sync_fetch_and_add(&x, (T)4);
    T z = __sync_sub_and_fetch(&x, (T)2);
    T w = __sync_val_compare_and_swap(&x, z, (T)77);
    bool b = __sync_bool_compare_and_swap(&x, (T)76, (T)1);
    T v = __sync_lock_test_and_set(&x, (T)1);
    printf("%d %d %d %d %d", (int)y, (int)z, (int)w, b, (int)v);
    __sync_lock_release(&x);
    printf(" %d\n", (int)x);
}

void others()
{
    int values[4];
    for (int i = 0; i < 4; i++)
        values[i] = i + 1;
    int *p = values;
    int *before = __atomic_fetch_add(&p, sizeof(int), __ATOMIC_SEQ_CST);
    printf("%d %d", *before, *p);
    int *other = &values[3];
    __atomic_store_n(&p, other, __ATOMIC_SEQ_CST);
    printf(" %d\n", *__atomic_load_n(&p, __ATOMIC_SEQ_CST));
    Pair read, wanted = {1, 2}, next = {3, 4};
    __atomic_load(&pair, &read, __ATOMIC_SEQ_CST);
    bool swapped = __atomic_compare_exchange(&pair, &wanted, &next, false,
                                             __ATOMIC_SEQ_CST, 0);
    bool again = __atomic_compare_exchange(&pair, &wanted, &next, false,
                                           __ATOMIC_SEQ_CST, 0);
    printf("%d %d %d %d %d %d", (int)read.a, (int)read.b, swapped, again, (int)wanted.a,
           (int)pair.b);
    Pair last = {7, 8};
    __atomic_exchange(&pair, &last, &read, __ATOMIC_SEQ_CST);
    printf(" %d %d\n", (int)read.b, (int)pair.a);
    double d = 1.5, e = 2.5, f;
    __atomic_exchange(&d, &e, &f, __ATOMIC_SEQ_CST);
    __atomic_store(&e, &f, __ATOMIC_SEQ_CST);
    bool flag = false;
    bool set = __atomic_test_and_set(&flag, __ATOMIC_SEQ_CST);
    bool set_again = __atomic_test_and_set(&flag, __ATOMIC_SEQ_CST);
    __atomic_clear(&flag, __ATOMIC_SEQ_CST);
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
    __sync_synchronize();
    printf("%g %g %g %d %d %d\n", d, e, f, set, set_again, flag);
}

int passed_on(int count, __builtin_va_list list)
{
    int sum = 0;
    for (int i = 0; i < count; i++)
        sum = sum * 10 + __builtin_va_arg(list, int);
    return sum;
}

int listed(int count, ...)
{
    __builtin_va_list list, copy;
    __builtin_va_start(list, count);
    __builtin_va_copy(copy, list);
    int first = __builtin_va_arg(list, int);
    int all = passed_on(count, copy);
    __builtin_va_end(copy);
    __builtin_va_end(list);
    return first * 1000000 + all;
}

struct Large {
    long a, b, c;
};
struct Mixed {
    double d;
    int i;
};

void kinds(const char *names, ...)
{
    __builtin_va_list list;
    __builtin_va_start(list, names);
    for (; *names; names++) {
        if (*names == 'd') {
            printf("%g ", __builtin_va_arg(list, double));
        } else if (*names == 'p') {
            printf("%s ", __builtin_va_arg(list, const char *));
        } else if (*names == 'L') {
            Large large = __builtin_va_arg(list, Large);
            printf("%ld ", large.a + large.b + large.c);
        } else if (*names == 'M') {
            Mixed mixed = __builtin_va_arg(list, Mixed);
            printf("%g/%d ", mixed.d, mixed.i);
        } else {
            printf("%lld ", __builtin_va_arg(list, long long));
        }
    }
    __builtin_va_end(list);
    printf("\n");
}

int main()
{
    integer<signed char>(100, 7);
    integer<unsigned short>(65000, 700);
    integer<int>(-9, 3);
    integer<Word>(Word(1) << (sizeof(Word) * 8 - 24), 12345);
    others();
    printf("%d\n", listed(4, 1, 2, 3, 4));
    Large large = {1, 2, 3};
    Mixed mixed = {2.5, 6};
    kinds("ldpLMldddddddddl", 1ll, 2.5, "text", large, mixed, -4ll, 1., 2., 3.,
          4., 5., 6., 7., 8., 9., 11ll);
    return 0;
}
